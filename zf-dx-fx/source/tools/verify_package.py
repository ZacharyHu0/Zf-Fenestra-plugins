#!/usr/bin/env python3
"""Independent package validation for zf-dx-fx (Fenestra v1.0 host validator).

Usage: python verify_package.py --fenestra-src <checkout> --wlm <dxfx.wlm> \
           --module-json <module.json> --out <verify.json>
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--wlm", required=True, type=Path)
    ap.add_argument("--module-json", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()
    fen = args.fenestra_src.resolve()
    sys.path.insert(0, str(fen))
    from host.module_header import validate_package, entry_abi  # noqa: E402

    target = json.loads((fen / "targets" / "zf-c301.json").read_text(encoding="utf-8"))
    identity = bytes.fromhex(target["module_identity"])
    data = args.wlm.read_bytes()
    validate_package(data, identity)
    mj = json.loads(args.module_json.read_text(encoding="utf-8"))
    entry = mj["modules"][0]
    pre = mj["preflight"]
    result = {
        "verdict": "PASS",
        "wlm_bytes": len(data),
        "wlm_sha256": hashlib.sha256(data).hexdigest(),
        "module_id": entry["id"],
        "module_file": entry["file"],
        "sha256_matches_module_json": hashlib.sha256(data).hexdigest() == entry["sha256"],
        "bytes_match_module_json": len(data) == entry["bytes"] == pre["package_bytes"],
        "entry_abi": entry_abi(data),
        "target": mj["target"],
        "preflight": pre,
        "validate_package": "OK",
    }
    if not (result["sha256_matches_module_json"] and result["bytes_match_module_json"]):
        result["verdict"] = "FAIL"
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))
    return 0 if result["verdict"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
