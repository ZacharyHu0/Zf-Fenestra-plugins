#!/usr/bin/env python3
"""Build the lean native v4 battery module (Fenestra v1.0, Zf C3.01).

Usage:
  python tools/build_v4.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> [--output build]
"""
from __future__ import annotations
import argparse, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
V4 = HERE.parent
SRC = V4 / "src"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--output", type=Path, default=V4 / "build" / "zf-batt-num")
    a = ap.parse_args()
    sdk = a.fenestra_src.resolve()
    builder = sdk / "host" / "build_sdk_module.py"
    if not builder.is_file():
        ap.error(f"Fenestra v1.0 builder not found: {builder}")
    cmd = [
        sys.executable, str(builder), str(SRC / "zf_bat_v4.c"),
        "--native", "--id", "zf-batt-num", "--target", "zf-c301",
        "--required", "0x3f0000", "--optimize", "z",
        "--include-dir", str(SRC), "--output-dir", str(a.output.resolve()), "--overwrite",
    ]
    return subprocess.run(cmd, cwd=sdk).returncode


if __name__ == "__main__":
    raise SystemExit(main())
