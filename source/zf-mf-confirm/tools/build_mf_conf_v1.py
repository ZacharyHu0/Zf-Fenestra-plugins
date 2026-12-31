#!/usr/bin/env python3
"""Build the zf-mf-confirm Fenestra v1.0 EL0 plugin (mf-conf.wlm) for Nikon Zf C3.01.

Usage:
  python tools/build_mf_conf_v1.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \\
      [--output build/mf-conf-v1-20261231] [--overwrite]

The Fenestra source tree must be tag v1.0.0-zf-c301
(commit be60ed0cbd80f2053021be73543f084c648e437e, tarball SHA-256
bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b).
No camera connection, card access, or firmware flashing is performed.
"""
from __future__ import annotations

import argparse
import hashlib
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
BUILD_SRC = PLUGIN / "src" / "v1.0"
DEFAULT_OUTPUT = PLUGIN / "build" / "mf-conf-v1-20261231"

ID = "mf-conf"
TARGET = "zf-c301"
REQUIRED = "0x3b0000"  # FX_SDK_QUERY|MEMORY|NATIVE|MENU|BINDING (same mask as v0.x)
NATIVE_STACK = "65536"  # match v0.x stocklike module
USER_STACK = "65536"
LIFECYCLE = "resident"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    ap.add_argument("--overwrite", action="store_true")
    args = ap.parse_args(argv)

    fen = args.fenestra_src.resolve()
    builder = fen / "host" / "build_sdk_module.py"
    if not builder.is_file():
        ap.error(f"Fenestra builder not found: {builder}")
    out_dir = args.output
    if not out_dir.is_absolute():
        out_dir = (Path.cwd() / out_dir).resolve()
    else:
        out_dir = out_dir.resolve()
    if out_dir.exists() and any(out_dir.iterdir()) and not args.overwrite:
        ap.error(f"output directory exists and is not empty: {out_dir}")

    cmd = [
        sys.executable, str(builder), str(BUILD_SRC / "module.c"),
        "--source", str(BUILD_SRC / "native_sdk.c"),
        "--id", ID, "--target", TARGET,
        "--required", REQUIRED,
        "--native-stack-bytes", NATIVE_STACK,
        "--user-stack-bytes", USER_STACK,
        "--lifecycle-tier", LIFECYCLE,
        "--output-dir", str(out_dir),
    ]
    if args.overwrite:
        cmd.append("--overwrite")
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=600)
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-6000:])
        return p.returncode
    wlm = out_dir / f"{ID}.wlm"
    if not wlm.is_file():
        sys.stderr.write(f"builder succeeded but {ID}.wlm not found in {out_dir}\n")
        return 1
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={sha256(wlm)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
