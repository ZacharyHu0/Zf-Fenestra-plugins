#!/usr/bin/env python3
"""Independent package validation for zf-battery-num (Fenestra v1.0 host validator).

Usage:
  python tools/verify_package.py --fenestra-src <checkout> --wlm <zf-battery-num.wlm> \
      [--module-json <module.json>] [--out evidence/package-verify.json]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src" / "battery_zf"
MODULE_ID = "zf-battery-num"
WLM_NAME = "zf-battery-num.wlm"
DEFAULT_WLM = PLUGIN.parents[1] / "dist" / "zf-battery-num" / WLM_NAME
EXPECTED_BLOB_SHA256 = "652da5409c69638553f2554c3d27b68b8324605a75cc16db531e7df26c0723a0"
EXPECTED_BLOB_OFFSETS = {"fm_control": 4708, "fm_dispatch": 4624, "fm_state_pointer": 6952}


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--wlm", type=Path, default=DEFAULT_WLM)
    ap.add_argument("--module-json", type=Path, default=None)
    ap.add_argument("--out", type=Path, default=None)
    args = ap.parse_args()
    fen = args.fenestra_src.resolve()
    sys.path.insert(0, str(fen))
    from host.module_header import validate_package  # noqa: E402

    target = json.loads((fen / "targets" / "zf-c301.json").read_text(encoding="utf-8"))
    identity = bytes.fromhex(target["module_identity"])
    data = args.wlm.read_bytes()
    validated = validate_package(data, identity)
    result = {
        "verdict": "PASS",
        "module_id": MODULE_ID,
        "module_file": WLM_NAME,
        "wlm_bytes": len(data),
        "wlm_sha256": sha(data),
        "target": "zf-c301",
        "module_identity": identity.hex(),
        "validate_package": "OK",
        "preflight": validated,
    }
    checks = {
        "magic_fenestra": data[:8] == b"FENESTRA",
        "identity_matches_zf_c301": data[24:56] == identity,
        "required_caps_0x3b0000": int.from_bytes(data[108:116], "little") == 0x3B0000,
        "entry_abi_services": int.from_bytes(data[116:120], "little") == 1,
        "package_bytes_match": len(data) == validated["package_bytes"],
        "contains_zf_battery_num": b"zf-battery-num" in data,
        "no_old_module_names": (b"show-battery-num-zf" not in data and b"show-bat-num-zf" not in data),
    }
    blob_bytes = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})",
                                                      (SRC / "native_blob.h").read_text()))
    header = (SRC / "native_blob.h").read_text()
    offsets_ok = all(f"#define {macro} {expected}u" in header for macro, expected in {
        "FM_CONTROL_OFFSET": EXPECTED_BLOB_OFFSETS["fm_control"],
        "FM_DISPATCH_OFFSET": EXPECTED_BLOB_OFFSETS["fm_dispatch"],
        "FM_STATE_POINTER_OFFSET": EXPECTED_BLOB_OFFSETS["fm_state_pointer"],
    }.items())
    checks["blob_sha256"] = sha(blob_bytes) == EXPECTED_BLOB_SHA256
    checks["blob_offsets"] = offsets_ok
    checks["blob_in_package_once"] = data.count(blob_bytes) == 1
    result["native_companion"] = {
        "bytes": len(blob_bytes),
        "sha256": sha(blob_bytes),
        "offsets": EXPECTED_BLOB_OFFSETS,
        "in_package_count": data.count(blob_bytes),
    }
    if args.module_json is not None:
        mj = json.loads(args.module_json.read_text(encoding="utf-8"))
        entry = mj["modules"][0]
        pre = mj["preflight"]
        checks["module_json_sha256_matches"] = sha(data) == entry["sha256"]
        checks["module_json_bytes_match"] = len(data) == entry["bytes"] == pre["package_bytes"]
        checks["module_json_id_file"] = (entry["id"] == MODULE_ID and entry["file"] == WLM_NAME)
        checks["validate_package_equals_module_json"] = validated == pre
        matched = 0
        for path in sorted(SRC.iterdir()):
            if not path.is_file():
                continue
            digest = sha(path.read_bytes())
            key = f"external/{digest[:12]}/{path.name}"
            if key in mj.get("sources", {}):
                assert mj["sources"][key] == digest, path.name
                matched += 1
        result["module_json_match"] = {
            "module_id": entry["id"], "file": entry["file"],
            "sha256": entry["sha256"], "bytes": entry["bytes"],
            "compiled_source_hashes_matched": matched,
        }
        checks["module_json_compiled_sources_present"] = matched >= 6
    result["checks"] = checks
    if not all(checks.values()):
        result["verdict"] = "FAIL"
    text = json.dumps(result, indent=2) + "\n"
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    print(text)
    return 0 if result["verdict"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
