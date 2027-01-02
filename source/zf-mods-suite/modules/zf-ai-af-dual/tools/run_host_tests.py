#!/usr/bin/env python3
"""Build and run the host unit tests for the zf-ai-af port.

Usage: python run_host_tests.py --output <build dir> [--cc clang] [--cc-extra-arg ...]
"""
from __future__ import annotations

import argparse
import glob
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--cc", default="clang")
    ap.add_argument("--no-run", action="store_true")
    args = ap.parse_args(argv)

    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    incs = [
        SRC,
        SRC / "compat",
        SRC / "z8core" / "ai-af",
        SRC / "z8core" / "ai-af" / "include",
        SRC / "z8core" / "ai-af" / "m1",
        SRC / "core" / "include",
        SRC / "z8core" / "usb-diag" / "el1",
        SRC / "z8core" / "face-priority" / "include",
        SRC / "z8core" / "face-priority" / "xm6_neupro",
        SRC / "z8core" / "face-priority" / "integration",
        SRC / "z8core" / "face-priority" / "reid_engine",
    ]
    inc_args = []
    for d in incs:
        inc_args += ["-I", str(d)]

    sources = [
        HERE / "host_test.c",
        HERE / "host_neon_stubs.c",
        SRC / "aiaf_core.c",
        SRC / "aiaf_compat.c",
        SRC / "zf_bridge.c",
    ] + [Path(p) for p in sorted(glob.glob(str(SRC / "units" / "scalar_*.c")))]
    objs = []
    for i, s in enumerate(sources):
        o = out / f"host_{i}_{s.stem}.o"
        objs.append(o)
        cmd = [args.cc, "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Wno-error",
               *inc_args, "-c", str(s), "-o", str(o)]
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode != 0:
            sys.stderr.write(p.stdout + p.stderr)
            return p.returncode
    exe = out / ("host_test.exe" if sys.platform == "win32" else "host_test")
    p = subprocess.run([args.cc, *map(str, objs), "-o", str(exe)],
                       capture_output=True, text=True)
    if p.returncode != 0:
        sys.stderr.write(p.stdout + p.stderr)
        return p.returncode
    if args.no_run:
        print(f"PASS build {exe}")
        return 0
    p = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(p.stdout)
    sys.stderr.write(p.stderr)
    return p.returncode


if __name__ == "__main__":
    raise SystemExit(main())
