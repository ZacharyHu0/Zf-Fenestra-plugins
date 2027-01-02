#!/usr/bin/env python3
import argparse, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "src"
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cc", default="clang")
    ap.add_argument("--output", required=True, type=Path)
    a = ap.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    exe = a.output / "host_test.exe"
    cmd = [a.cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-I", str(SRC),
           str(HERE / "host_test.c"), str(SRC / "vrguide_core.c"), str(SRC / "vrguide_sha256.c"),
           "-o", str(exe)]
    p = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(p.stdout); sys.stderr.write(p.stderr)
    if p.returncode: return p.returncode
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.stderr: print(r.stderr, file=sys.stderr)
    (a.output / "host-test-output.txt").write_text(r.stdout, encoding="utf-8")
    return r.returncode
if __name__ == "__main__":
    raise SystemExit(main())
