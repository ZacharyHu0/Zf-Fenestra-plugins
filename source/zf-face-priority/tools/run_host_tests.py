#!/usr/bin/env python3
"""Build and run the host unit tests for the zf-face-priority port (scalar core).

Usage: python run_host_tests.py --output <build dir> [--cc clang]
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
    args = ap.parse_args(argv)

    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    incs = [
        SRC,
        SRC / "z8core" / "face-priority",
        SRC / "z8core" / "face-priority" / "include",
        SRC / "z8core" / "face-priority" / "ui",
        SRC / "z8core" / "face-priority" / "reid_engine",
        SRC / "z8core" / "face-priority" / "a1a",
        SRC / "z8core" / "face-priority" / "bodynp",
        SRC / "z8core" / "ai-af",
        SRC / "z8core" / "ai-af" / "include",
        SRC / "z8core" / "core-include",
    ]
    inc_args = []
    for d in incs:
        inc_args += ["-I", str(d)]

    sources = [HERE / "host_test.c", HERE / "host_neon_stubs.c", SRC / "faceprio_core.c", SRC / "zf_bridge.c", SRC / "zf_box.c", SRC / "zf_card_io.c", SRC / "zf_face_gallery.c", SRC / "zf_face_img.c", SRC / "zf_face_engine.c", SRC / "zf_frame.c", SRC / "zf_reid.c"] + [
        Path(p) for p in sorted(glob.glob(str(SRC / "units" / "scalar_*.c")))
    ]
    objs = []
    for i, s in enumerate(sources):
        o = out / f"host_{i}_{s.stem}.o"
        objs.append(o)
        cmd = [args.cc, "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-DZF_BRIDGE_HOST_TEST", *inc_args,
               "-c", str(s), "-o", str(o)]
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode != 0:
            sys.stderr.write(p.stdout + p.stderr)
            return p.returncode
    exe = out / ("host_test.exe" if sys.platform == "win32" else "host_test")
    p = subprocess.run([args.cc, *map(str, objs), "-o", str(exe)], capture_output=True, text=True)
    if p.returncode != 0:
        sys.stderr.write(p.stdout + p.stderr)
        return p.returncode
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    return r.returncode


if __name__ == "__main__":
    raise SystemExit(main())
