#!/usr/bin/env python3
"""Reproducible offline builder for the Fenestra v1.0 Zf zf-mf-conf plugin.

Generates src/v1.0-lite/lite_patch.h from the pinned stock EG and the in-tree
legacy helper/threshold blocks, then invokes Fenestra v1.0 host/build_sdk_module.py.
Never connects to a camera or writes a card.
"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import sys

HERE = Path(__file__).resolve().parent.parent
ROOT = HERE.parent.parent
UPSTREAM = HERE / "build" / "upstream" / "Fenestra-1.0.0-zf-c301"
SRC = HERE / "src" / "v1.0-lite"
OUT = HERE / "build" / "zf-mf-conf-v1-20270101"
FIRMWARE = ROOT / "firmware" / "official_Zf_firmware_archives" / "decrypt" / "EGZF301.BIN"
ID = "zf-mf-conf"
TARGET = "zf-c301"
REQUIRED = "0x3b0000"
NATIVE_STACK = "32768"
USER_STACK = "32768"
LIFECYCLE = "resident"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", default=str(UPSTREAM))
    ap.add_argument("--firmware", default=str(FIRMWARE))
    ap.add_argument("--output-dir", default=str(OUT))
    ap.add_argument("--skip-header-regen", action="store_true")
    args = ap.parse_args()
    upstream = Path(args.fenestra_src)
    out = Path(args.output_dir)
    if not (upstream / "host" / "build_sdk_module.py").is_file():
        raise SystemExit("missing Fenestra v1.0 tree: " + str(upstream))
    if not args.skip_header_regen:
        gen = subprocess.run([sys.executable, str(HERE / "tools" / "gen_lite_patch.py"),
                              "--firmware", args.firmware,
                              "--output", str(SRC / "lite_patch.h")], cwd=ROOT)
        if gen.returncode != 0:
            return gen.returncode
    cmd = [
        sys.executable,
        str(upstream / "host" / "build_sdk_module.py"),
        str(SRC / "module.c"),
        "--source", str(SRC / "native_sdk.c"),
        "--include-dir", str(SRC),
        "--id", ID,
        "--target", TARGET,
        "--required", REQUIRED,
        "--native-stack-bytes", NATIVE_STACK,
        "--user-stack-bytes", USER_STACK,
        "--lifecycle-tier", LIFECYCLE,
        "--optimize", "s",
        "--output-dir", str(out),
        "--overwrite",
    ]
    print(" ".join(cmd))
    result = subprocess.run(cmd, cwd=upstream)
    if result.returncode != 0:
        return result.returncode
    meta = json.loads((out / "module.json").read_text(encoding="utf-8"))
    wlm = out / "zf-mf-conf.wlm"
    print(json.dumps({
        "module": meta["modules"][0],
        "preflight": meta["preflight"],
        "wlm": str(wlm),
        "sha256": hashlib.sha256(wlm.read_bytes()).hexdigest(),
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
