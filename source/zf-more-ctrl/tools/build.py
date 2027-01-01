#!/usr/bin/env python3
"""Build zf-more-ctrl diag1 (native v4, Fenestra v1.0, Nikon Zf C3.01).

Usage:
  python source/zf-more-ctrl/tools/build.py --fenestra-src <path-to-fenestra-v1> \
      [--output source/zf-more-ctrl/build/zf-more-ctrl] [--overwrite]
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
MODULE_ID = "zf-more-ctrl"
TARGET = "zf-c301"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", type=Path, default=Path("fenestra-v1"),
                    help="Fenestra v1.0 source tree (contains host/build_sdk_module.py)")
    ap.add_argument("--output", type=Path, default=PLUGIN / "build" / "zf-more-ctrl")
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
        sys.executable, str(builder), str(SRC / "fenestra_native.c"),
        "--native", "--id", MODULE_ID, "--target", TARGET,
        "--no-werror", "--optimize", "s", "--version", "1.0.0",
        "--include-dir", str(SRC),
        "--output-dir", str(out_dir), "--overwrite",
    ]
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=600)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-8000:])
        return p.returncode
    wlm = out_dir / f"{MODULE_ID}.wlm"
    if not wlm.is_file():
        sys.stderr.write(f"builder succeeded but {wlm.name} not found in {out_dir}\n")
        return 1
    receipt = {
        "schema": "zf-more-ctrl-build/v1",
        "module_id": MODULE_ID,
        "target": TARGET,
        "wlm_name": wlm.name,
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "source_hashes": {
            path.relative_to(SRC).as_posix(): sha256(path)
            for path in sorted(SRC.rglob("*")) if path.is_file()
        },
        "builder": "Fenestra v1.0 host/build_sdk_module.py",
        "command": [
            "build_sdk_module.py", "src/fenestra_native.c", "--native",
            "--id", MODULE_ID, "--target", TARGET, "--no-werror",
            "--optimize", "s", "--version", "1.0.0",
        ],
    }
    mj = out_dir / "module.json"
    if mj.is_file():
        receipt["module_json"] = json.loads(mj.read_text(encoding="utf-8"))
    (out_dir / "build_receipt.json").write_text(
        json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
