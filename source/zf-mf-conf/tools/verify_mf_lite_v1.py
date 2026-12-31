#!/usr/bin/env python3
"""Offline verification for the Fenestra v1.0 Zf zf-mf-conf module (zf-mf-conf.wlm).

Checks Fenestra v1.0 validate_package, generated lite_patch.h branch encodings /
template / hashes, absence of the old 54,416 B clone blobs and trace strings,
the page label, and overlap with Zf NOR protected ranges.
No camera, emulation or flash operation is performed.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import sys

HERE = Path(__file__).resolve().parent.parent
WORKSPACE = HERE.parent.parent
PATCH_H = HERE / "src" / "v1.0-lite" / "lite_patch.h"
BASE = 0x40160000
EG_SHA = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
SITE_EXPECT = {
    0x40e10c8c: (0x3500032a, "b", 0x300),
    0x40db1da0: (0x9400fd94, "bl", 0x200),
    0x40db1da8: (0x9400fd92, "bl", 0x200),
    0x40db20d0: (0x9400fcc8, "bl", 0x200),
}
CLONE_FILES = ["native.bin", "task.bin", "postprocess.bin", "display.bin", "classifier.bin", "indicator.bin"]
TITLE = b"MF confirm for non-CPU lens"


def bytes_from_c_array(text: str) -> bytes:
    return bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]{2}", text))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--wlm", default=str(HERE / "build" / "zf-mf-conf-v1-20270101" / "zf-mf-conf.wlm"))
    ap.add_argument("--fenestra-src", default=str(HERE / "build" / "upstream" / "Fenestra-1.0.0-zf-c301"))
    ap.add_argument("--firmware", default=str(WORKSPACE / "firmware" / "official_Zf_firmware_archives" / "decrypt" / "EGZF301.BIN"))
    ap.add_argument("--old-native-dir", default=str(WORKSPACE / "tmp" / "build" / "mf-native-stocklike-20261117"))
    ap.add_argument("--patch-header", default=str(PATCH_H))
    ap.add_argument("--out")
    args = ap.parse_args()

    upstream = Path(args.fenestra_src)
    eg_path = Path(args.firmware)
    old_dir = Path(args.old_native_dir)
    patch_h = Path(args.patch_header)
    if not (upstream / "host" / "module_header.py").is_file():
        raise SystemExit("Fenestra v1.0 tree not found: " + str(upstream))
    if not eg_path.is_file():
        raise SystemExit("stock Zf EG image not found: " + str(eg_path))
    pydeps = WORKSPACE / "tmp" / "pydeps"
    if pydeps.is_dir():
        sys.path.insert(0, str(pydeps))
    sys.path.insert(0, str(upstream / "host"))
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN
    from module_header import validate_package

    md = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)

    def dis1(va: int, word: int):
        ins = next(md.disasm(struct.pack("<I", word), va))
        return ins.mnemonic, ins.op_str

    def branch_target(va: int, word: int):
        if (word & 0x7C000000) == 0x14000000 or (word & 0xFC000000) == 0x94000000:
            imm = word & 0x03FFFFFF
            if imm & 0x02000000:
                imm -= 0x04000000
            return ("bl" if (word & 0xFC000000) == 0x94000000 else "b"), va + imm * 4
        return None, None

    checks = {}
    info = {}
    wlm = Path(args.wlm)
    data = wlm.read_bytes()
    info["wlm"] = str(wlm)
    info["wlm_bytes"] = len(data)
    info["wlm_sha256"] = hashlib.sha256(data).hexdigest()
    info["card_stem"] = wlm.stem
    info["card_stem_len"] = len(wlm.stem)
    info["card_filesystem_note"] = "stem 10 chars > 8: exFAT required; FAT32 SFN-mangled ~ .wlm names are skipped by v1.0"
    profile = json.loads((upstream / "targets" / "zf-c301.json").read_text(encoding="utf-8"))
    identity = bytes.fromhex(profile["module_identity"])
    preflight = validate_package(data, identity)
    version, header_bytes, abi, isa = struct.unpack_from("<4I", data, 8)
    checks["validate_package_preflight"] = True
    checks["package_v3_header128_el0_abi1"] = version == 3 and header_bytes == 128 and abi == 1 and preflight["entry_abi"] == 1
    checks["required_0x3b0000"] = preflight["required"] == 0x3B0000
    checks["resident_32768_stacks"] = (preflight["lifecycle_tier"] == 0 and
                                       preflight["native_stack_bytes"] == 32768 and
                                       preflight["user_stack_bytes"] == 32768)
    checks["identity_zf_c301"] = data[24:56] == identity and identity.hex() == EG_SHA
    checks["card_filename_zf_mf_conf"] = wlm.name == "zf-mf-conf.wlm"
    checks["page_title_and_no_old_label"] = TITLE in data and b"v1 lite" not in data and b"MF confirm Zf" not in data

    eg = eg_path.read_bytes()[:79144341]
    checks["stock_eg_sha256"] = hashlib.sha256(eg).hexdigest() == EG_SHA

    absent = True
    checked_old = False
    for name in CLONE_FILES:
        path = old_dir / name
        blob = path.read_bytes() if path.is_file() else b""
        if blob:
            checked_old = True
        if len(blob) >= 64 and blob[:64] in data:
            absent = False
        if len(blob) >= 256 and blob[64:400] in data:
            absent = False
        if name == "native.bin" and len(blob) > 1024 and blob[0x4000:0x4100] in data:
            absent = False
    info["old_native_dir_present"] = checked_old
    checks["no_old_clone_blobs"] = absent and len(data) < 20000
    checks["no_trace_strings_in_binary"] = (b"MFLITE0" not in data) and (b"card.files" not in data)
    info["size_ratio_vs_old_v1_package"] = round(len(data) / 66242.0, 4)

    blocks_path = HERE / "src" / "v1.0-lite" / "legacy_native_blocks.bin"
    blocks = blocks_path.read_bytes()
    blocks_sha = hashlib.sha256(blocks).hexdigest()
    checks["legacy_blocks_312B_sha_pinned"] = (len(blocks) == 312 and
        blocks_sha == "2f82f7ef2a443c7d9600db878d2d4f385f07d16165238dd68ad22b92a40c45e7")
    old_native = old_dir / "native.bin"
    if old_native.is_file():
        old_bytes = old_native.read_bytes()
        checks["legacy_blocks_equal_old_native_slices"] = (len(old_bytes) == 54416 and
            blocks == old_bytes[0x200:0x2F8] + old_bytes[0x300:0x340])

    hdr = patch_h.read_text(encoding="utf-8")
    cave_va = int(re.search(r"#define LITE_CAVE_VA 0x([0-9a-f]+)ULL", hdr).group(1), 16)
    cave_bytes = int(re.search(r"#define LITE_CAVE_BYTES 0x([0-9a-f]+)u", hdr).group(1), 16)
    info["cave_va"] = hex(cave_va)
    checks["cave_4k_aligned"] = cave_va % 4096 == 0
    checks["cave_outside_nor_windows"] = not (0x40000000 <= cave_va < 0x48000000)

    m = re.search(r"LITE_CAVE_TEMPLATE\[LITE_CAVE_BYTES\] = \{(.*?)\}\;", hdr, re.S)
    template = bytes_from_c_array(m.group(1))
    checks["template_len_0x340"] = len(template) == cave_bytes == 0x340
    checks["template_state_slot_zero_placeholder"] = template[0x100:0x108] == bytes(8)
    got = struct.unpack_from("<Q", template, 0x118)[0]
    checks["template_got_slot_points_to_state_slot"] = got == cave_va + 0x100
    helper = blocks[:0xF8]
    threshold = blocks[0xF8:0x138]
    checks["helper_matches_old_blob"] = template[0x200:0x2F8] == helper
    diffs = [i for i in range(0x40) if template[0x300 + i] != threshold[i]]
    checks["threshold_only_two_tail_words_patched"] = diffs == [0x30, 0x31, 0x32, 0x33, 0x3C, 0x3D, 0x3E, 0x3F]
    tail1 = struct.unpack_from("<I", template, 0x330)[0]
    tail2 = struct.unpack_from("<I", template, 0x33C)[0]
    checks["threshold_tail_taken_to_0x40e10cf0"] = branch_target(cave_va + 0x330, tail1) == ("b", 0x40e10cf0)
    checks["threshold_tail_next_to_0x40e10c90"] = branch_target(cave_va + 0x33C, tail2) == ("b", 0x40e10c90)
    h_adrp = struct.unpack_from("<I", template, 0x218)[0]
    h_ldr = struct.unpack_from("<I", template, 0x224)[0]
    t_adrp = struct.unpack_from("<I", template, 0x304)[0]
    t_ldr = struct.unpack_from("<I", template, 0x308)[0]
    checks["helper_adrp_targets_cave_page"] = "#0x%x" % cave_va in dis1(cave_va + 0x218, h_adrp)[1]
    checks["helper_ldr_offset_0x118"] = "#0x118]" in dis1(cave_va + 0x224, h_ldr)[1]
    checks["threshold_adrp_targets_cave_page"] = "#0x%x" % cave_va in dis1(cave_va + 0x304, t_adrp)[1]
    checks["threshold_ldr_offset_0x100"] = "#0x100]" in dis1(cave_va + 0x308, t_ldr)[1]

    sites = []
    for sm in re.finditer(r"\{\s*0x([0-9a-f]+)ULL,\s*0x([0-9a-f]+)ULL,\s*0x([0-9a-f]+)u,\s*0x([0-9a-f]+)u,\s*\{([^}]*)\},\s*\{([^}]*)\}\s*\}", hdr, re.S):
        va = int(sm.group(1), 16)
        src_off = int(sm.group(2), 16)
        ow = int(sm.group(3), 16)
        rw = int(sm.group(4), 16)
        osha = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", sm.group(5)))
        rsha = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", sm.group(6)))
        sites.append((va, src_off, ow, rw, osha, rsha))
    checks["four_sites_parsed"] = len(sites) == 4
    site_report = []
    for va, src_off, ow, rw, osha, rsha in sites:
        exp = SITE_EXPECT.get(va)
        stock = eg[va - BASE:va - BASE + 4]
        stock_word = struct.unpack("<I", stock)[0]
        kind, target = branch_target(va, rw)
        ok = (exp is not None and stock_word == ow == exp[0] and kind == exp[1] and
              target == cave_va + exp[2] and src_off == va - 0x40000000 and
              osha == hashlib.sha256(struct.pack("<I", ow)).digest() and
              rsha == hashlib.sha256(struct.pack("<I", rw)).digest() and
              abs(target - va) < 0x8000000)
        site_report.append({"va": hex(va), "source_offset": hex(src_off), "orig": hex(ow),
                            "repl": hex(rw), "kind": kind, "target": hex(target) if target else None, "ok": ok})
    checks["all_sites_correct_and_in_range"] = all(s["ok"] for s in site_report) and len(site_report) == 4
    info["sites"] = site_report

    from platform_profiles import load
    from inspect_nor_cpu import verify_nor_cpu, merge_byte_ranges
    from inspect_nor_resource import verify_nor_resource
    from inspect_nvm_guard import inspect_nvm_guard
    p, data_eg = load("zf-c301", str(eg_path))
    nor_cpu = verify_nor_cpu("zf-c301", data_eg)
    resource = verify_nor_resource("zf-c301", data_eg)
    nvm = inspect_nvm_guard("zf-c301", data_eg)
    resource_ranges = [
        (resource["getter"], resource["getter"] + 20), (resource["getter2"], resource["getter2"] + 0x44),
        (resource["inner"], resource["inner"] + 40), (resource["describe"], resource["describe"] + 128),
        (resource["describe_inner"], resource["describe_inner"] + 236), (resource["descriptor"], resource["descriptor"] + 56),
        (resource["group"], resource["group"] + 64), (resource["bank_select"], resource["bank_select"] + 128),
        (resource["copy_submit"], resource["copy_submit"] + 0x108), (resource["copy_xlate"], resource["copy_xlate"] + 0x80),
        (resource["copy_wait"], resource["copy_wait"] + 0x80), (resource["copy_event_wait"], resource["copy_event_wait"] + 0x40),
    ]
    nvm_ranges = [(nvm[k], nvm[k] + 4) for k in ("write_schema_site", "read_schema_site", "write_block_site", "read_block_site", "erase_block_site")]
    merged = merge_byte_ranges([*nor_cpu["protected_ranges"], *resource_ranges, *nvm_ranges])
    def overlaps(a, b):
        return any(a < y and x < b for x, y in merged)
    checks["sites_not_in_protected_ranges"] = all(not overlaps(va, va + 4) for va, *_ in sites)
    checks["cave_not_in_protected_ranges"] = not overlaps(cave_va, cave_va + cave_bytes)
    info["protected_range_count"] = len(merged)

    result = dict(passed=all(checks.values()), checks=checks, info=info)
    text = json.dumps(result, indent=2)
    if args.out:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
