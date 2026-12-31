#!/usr/bin/env python3
"""Offline verification for the zf-mf-confirm Fenestra v1.0 Zf plugin.

Usage:
  python tools/verify_v1_port.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \\
      [--wlm <dist/zf-mf-confirm/mf-conf.wlm>] [--out <json>] \\
      [--v0x-native-bin <v0.x native.bin>]

Checks the packaged .wlm with Fenestra v1.0's own module_header.validate_package,
verifies the embedded native companion blob is the exact v0.x stocklike payload,
and statically audits the payload against the Fenestra v1.0 zf-c301 hook table
and UI profile constants. No camera, emulation, or flash operation is performed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
REPO = PLUGIN.parent.parent
DEFAULT_WLM = REPO / "dist" / "zf-mf-confirm" / "mf-conf.wlm"
DEFAULT_BLOB_HEADER = PLUGIN / "src" / "v1.0" / "native_blob.h"

ZF_IDENTITY = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
V0X_STOCKLIKE_BLOB_H_SHA256 = "7c095bdc6e1c2221b8eb29264b6cae19c4ba63f41e4160af58a0291fd6eb06ea"
PAYLOAD_BASE = 0x0C00000000
# (patch site, expected instruction word, expected branch target) from the
# v0.x stocklike build result.json; verified against the embedded blob.
V0X_PATCHES = [
    ("0xc00006bcc", 0x17FFE5CD, "0xc00000300"),
    ("0xc00009288", 0x97FFDBDE, "0xc00000200"),
    ("0xc00009290", 0x97FFDBDC, "0xc00000200"),
    ("0xc00009550", 0x97FFDB2C, "0xc00000200"),
]
CLONE_RANGES = [
    ("task", 0x40E25370, 580),
    ("postprocess", 0x40E26408, 10140),
    ("classifier", 0x40E10AC0, 4300),
    ("display", 0x40DB0B18, 5288),
    ("indicator", 0x40DB2080, 264),
]
GUI_PROFILE_KEYS = {
    "GUI_VALUE_CHILD_ID": 18711,
    "GUI_MUTEX": 0xA03408B68,
    "GUI_LOCK_FN": 0x40D31444,
    "GUI_UNLOCK_FN": 0x40D313F0,
    "GUI_CURRENT_PAGE": 0x403E49D4,
    "GUI_MARK_DIRTY": 0x403FB644,
}


def parse_int(v):
    return int(v, 16) if isinstance(v, str) else int(v)


def load_blob_header(path: Path) -> bytes:
    text = path.read_text(encoding="utf-8")
    m = re.search(r"fm_native_blob\[FM_CODE_BYTES\]=\{(.*?)\};", text, re.S)
    if not m:
        raise ValueError("fm_native_blob array not found")
    return bytes(int(x) for x in re.findall(r"\d+", m.group(1)))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--wlm", type=Path, default=DEFAULT_WLM)
    ap.add_argument("--blob-header", type=Path, default=DEFAULT_BLOB_HEADER)
    ap.add_argument("--v0x-native-bin", type=Path, default=None)
    ap.add_argument("--out", type=Path, default=None)
    args = ap.parse_args()

    root = args.fenestra_src.resolve()
    wlm_path = args.wlm.resolve()
    if not (root / "host" / "module_header.py").is_file():
        raise SystemExit(f"Fenestra v1.0 tree not found: {root}")
    data = wlm_path.read_bytes()
    checks = {}
    info = {}

    sys.path.insert(0, str(root / "host"))
    sys.path.insert(0, str(root / "emulation"))
    from module_header import validate_package  # noqa: E402
    profile = json.loads((root / "targets" / "zf-c301.json").read_text(encoding="utf-8"))
    identity = bytes.fromhex(profile["module_identity"])
    preflight = validate_package(data, identity)
    checks["identity_is_zf_c301"] = data[24:56] == identity and identity.hex() == ZF_IDENTITY
    checks["body_sha256_ok"] = hashlib.sha256(data[128:]).digest() == data[56:88]
    version, header_bytes, abi, isa = struct.unpack_from("<4I", data, 8)
    checks["package_version_3"] = version == 3
    checks["header_bytes_128"] = header_bytes == 128
    checks["el0_service_entry_abi"] = preflight["entry_abi"] == 1
    checks["required_mask_v0x_same"] = preflight["required"] == 0x3B0000
    checks["resident_lifecycle"] = preflight["lifecycle_tier"] == 0 and preflight["lifecycle_tier_name"] == "resident"
    checks["native_stack_64k"] = preflight["native_stack_bytes"] == 65536
    checks["user_stack_64k"] = preflight["user_stack_bytes"] == 65536
    info["wlm"] = str(wlm_path)
    info["wlm_bytes"] = len(data)
    info["wlm_sha256"] = hashlib.sha256(data).hexdigest()
    info["preflight"] = preflight
    info["target_profile_sha256"] = profile["sha256"]

    blob_header = args.blob_header.resolve()
    blob = load_blob_header(blob_header)
    checks["blob_header_hash_matches_v0x_stocklike_source"] = hashlib.sha256(blob_header.read_bytes()).hexdigest() == V0X_STOCKLIKE_BLOB_H_SHA256
    checks["blob_size_54416"] = len(blob) == 54416
    if args.v0x_native_bin is not None:
        checks["blob_equals_v0x_native_bin"] = blob == args.v0x_native_bin.resolve().read_bytes()
    patch_results = []
    for site_hex, after, target_hex in V0X_PATCHES:
        site = int(site_hex, 16)
        word = struct.unpack_from("<I", blob, site - PAYLOAD_BASE)[0]
        target_ok = None
        if (word & 0x7C000000) == 0x14000000 or (word & 0xFC000000) == 0x94000000:
            imm = word & 0x03FFFFFF
            if imm & 0x02000000:
                imm -= 0x04000000
            target_ok = (site + imm * 4) == int(target_hex, 16)
        patch_results.append({"site": site_hex, "word_matches_after": word == after, "target_matches": target_ok})
    checks["all_four_stocklike_patch_words_match"] = all(p["word_matches_after"] and p["target_matches"] for p in patch_results)
    info["v0x_patch_audit"] = patch_results

    from build_port_core import standard_core_hooks  # noqa: E402
    hooks = standard_core_hooks("zf-c301")
    hook_set = set(hooks)
    overlap = []
    for name, start, size in CLONE_RANGES:
        for h in hook_set:
            if start <= h < start + size:
                overlap.append({"clone": name, "hook": hex(h), "symbol": hooks[h]})
    checks["no_v1_hook_inside_cloned_stock_ranges"] = not overlap
    direct = []
    for off in range(0, len(blob), 4):
        w = struct.unpack_from("<I", blob, off)[0]
        if (w & 0x7C000000) == 0x14000000 or (w & 0xFC000000) == 0x94000000:
            imm = w & 0x03FFFFFF
            if imm & 0x02000000:
                imm -= 0x04000000
            target = PAYLOAD_BASE + off + imm * 4
            if target in hook_set:
                direct.append({"pc": hex(PAYLOAD_BASE + off), "target": hex(target), "symbol": hooks[target]})
    checks["no_direct_branch_into_v1_hooks"] = not direct
    veneer_targets = []
    for start, end in [(0xB000, 0xB000 + 1408), (0xD000, 0xD000 + 1168)]:
        for off in range(start, end, 16):
            w0, w1, target = struct.unpack_from("<IIQ", blob, off)
            if w0 == 0x58000050 and w1 == 0xD61F0200:
                veneer_targets.append(target)
    veneer_hook_hits = sorted({hex(t) for t in veneer_targets if t in hook_set})
    checks["no_veneer_target_is_v1_hook"] = not veneer_hook_hits
    info["v1_core_hook_count"] = len(hooks)
    info["v1_core_hook_overlap_with_clones"] = overlap
    info["direct_branches_to_v1_hooks"] = direct
    info["veneer_targets"] = len(veneer_targets)
    info["veneer_targets_that_are_v1_hooks"] = veneer_hook_hits
    info["clone_ranges"] = [{"name": n, "start": hex(s), "size": z} for n, s, z in CLONE_RANGES]

    port = profile.get("port", {})
    gui = {}
    for key, want in GUI_PROFILE_KEYS.items():
        got = parse_int(port.get(key, -1))
        gui[key] = {"profile": hex(got) if got >= 0 else None, "expected": hex(want), "match": got == want}
    checks["gui_profile_constants_used_by_graphical_switch"] = all(v["match"] for v in gui.values())
    info["gui_profile_checks"] = gui
    checks["menu_text_hook_site_is_profile_text_getter"] = parse_int(profile["functions"]["camera.menu.text.get"]) == 0x40338EE8
    info["notes"] = [
        "v1.0 hooks 0x40338ee8 to fx_zf_menu_text -> fx_port_menu_text; stock IDs (<stock_text_count) fall through to the original text tables and module UI text IDs are resolved by fx_port_module_text/fx_native_ui_text.",
        "v1.0 leaves the mf-confirm pointer slots 0xa03a0b378 / 0xa036841c8 untouched (not present in zf-c301 profile or Core hook table).",
        "Runtime behavior (early-boot slot registration timing, v1.0 UI switch row draw path, real camera MF behavior) is NOT verified by this static audit.",
    ]

    failed = [k for k, v in checks.items() if not v]
    receipt = {"status": "PASS" if not failed else "FAIL", "checks": checks, "failed": failed, "info": info}
    text = json.dumps(receipt, indent=2)
    if args.out:
        out = args.out.resolve()
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if not failed else 1


if __name__ == "__main__":
    raise SystemExit(main())
