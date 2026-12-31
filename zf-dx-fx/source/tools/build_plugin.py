#!/usr/bin/env python3
"""Build the zf-dx-fx Fenestra v1.0 native v4 plugin (.wlm) for Nikon Zf C3.01.

Usage:
  python tools/build_plugin.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> --output <dir>

Output: <dir>/dxfx.wlm + module.json + build_receipt.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--overwrite", action="store_true")
    args = ap.parse_args(argv)

    fen = args.fenestra_src.resolve()
    out_dir = args.output.resolve()
    builder = fen / "host" / "build_sdk_module.py"
    if not builder.is_file():
        ap.error(f"Fenestra builder not found: {builder}")
    if out_dir.exists() and any(out_dir.iterdir()) and not args.overwrite:
        ap.error(f"output directory exists and is not empty: {out_dir}")

    cmd = [
        sys.executable, str(builder), str(SRC / "dxfx.c"),
        "--native", "--id", "dxfx", "--target", "zf-c301",
        "--no-werror", "--optimize", "2",
        "--include-dir", str(SRC),
        "--output-dir", str(out_dir), "--overwrite",
    ]
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=600)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-6000:])
        return p.returncode
    wlm = out_dir / "dxfx.wlm"
    if not wlm.is_file():
        sys.stderr.write("builder succeeded but dxfx.wlm not found\n")
        return 1
    module_json = out_dir / "module.json"
    receipt = {
        "schema": "zf-dx-fx-build/v1",
        "module_id": "dxfx",
        "target": "zf-c301",
        "wlm": str(wlm.resolve()),
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "source_hashes": {
            str(p.relative_to(SRC)): sha256(p)
            for p in sorted(SRC.rglob("*")) if p.is_file()
        },
        "builder": "Fenestra host/build_sdk_module.py",
        "builder_requires": {
            "tag": "v1.0.0-zf-c301",
            "commit": "be60ed0cbd80f2053021be73543f084c648e437e",
            "tarball_sha256": "bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b",
        },
        "command": cmd,
    }
    if module_json.is_file():
        receipt["module_json"] = json.loads(module_json.read_text(encoding="utf-8"))
    (out_dir / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
