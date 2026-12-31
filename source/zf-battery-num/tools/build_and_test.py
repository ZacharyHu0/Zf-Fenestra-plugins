#!/usr/bin/env python3
"""Build the zf-battery-num Fenestra v1.0 .wlm and run the host test suite.

Usage:
  python tools/build_and_test.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> [--output build]

The Fenestra v1.0 SDK source tree is required for host/build_sdk_module.py and
include/ headers. Host tests are compiled with ASan+UBSan (WSL gcc on Windows,
native gcc on Linux/macOS).
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src" / "battery_zf"
MODULE_ID = "zf-battery-num"
TARGET = "zf-c301"
REQUIRED = "0x3b0000"
TESTS = ("native", "loader", "ui", "status", "preferences")


def wsl_path(path: Path) -> str:
    resolved = str(path.resolve()).replace("\\", "/")
    if len(resolved) > 1 and resolved[1] == ":":
        return "/mnt/" + resolved[0].lower() + resolved[2:]
    return resolved


def run(args: list[str], *, cwd: Path | None = None, timeout: int = 180) -> dict:
    proc = subprocess.run(args, cwd=cwd, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout)
    return {"command": args, "exit": proc.returncode,
            "stdout": proc.stdout, "stderr": proc.stderr}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fenestra-src", required=True, type=Path,
                        help="Fenestra v1.0 v1.0.0-zf-c301 source checkout")
    parser.add_argument("--output", type=Path, default=PLUGIN / "build")
    parser.add_argument("--wsl-distro", default="ubuntu2404")
    parser.add_argument("--timeout", type=int, default=180)
    args = parser.parse_args()
    sdk = args.fenestra_src.resolve()
    builder = sdk / "host" / "build_sdk_module.py"
    if not builder.is_file():
        parser.error(f"Fenestra v1.0 builder not found: {builder}")
    build = args.output.resolve()
    build.mkdir(parents=True, exist_ok=True)
    wlm_dir = build / "wlm"
    build_cmd = [
        sys.executable, str(builder),
        str(SRC / "module.c"),
        "--id", MODULE_ID,
        "--target", TARGET,
        "--required", REQUIRED,
        "--optimize", "s",
        "--source", str(SRC / "native_sdk.c"),
        "--output-dir", str(wlm_dir),
        "--overwrite",
    ]
    b = run(build_cmd, cwd=sdk, timeout=args.timeout * 2)
    (build / "wlm-build.json").write_text(b["stdout"], encoding="utf-8")
    (build / "wlm-build.stderr").write_text(b["stderr"], encoding="utf-8")
    report = {"module_build": {"exit": b["exit"], "stdout": b["stdout"], "stderr": b["stderr"]}}
    if b["exit"] != 0:
        sys.stderr.write(b["stdout"][-6000:] + b["stderr"][-6000:])
        (build / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        return 1

    tests_dir = build / "tests"
    tests_dir.mkdir(parents=True, exist_ok=True)
    results = []
    ok = True
    for name in TESTS:
        src = SRC / f"test_{name}.c"
        exe = tests_dir / f"test-{name}"
        if os.name == "nt":
            compile_cmd = [
                "wsl.exe", "-d", args.wsl_distro, "-e", "gcc",
                "-std=c11", "-Wall", "-Wextra", "-Werror", "-g",
                "-fsanitize=address,undefined",
                "-I" + wsl_path(sdk / "include"),
                wsl_path(src), "-o", wsl_path(exe),
            ]
        else:
            compile_cmd = [
                "gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-g",
                "-fsanitize=address,undefined",
                "-I" + str(sdk / "include"), str(src), "-o", str(exe),
            ]
        c = run(compile_cmd, timeout=args.timeout)
        r = None
        if c["exit"] == 0:
            run_cmd = (["wsl.exe", "-d", args.wsl_distro, "-e", wsl_path(exe)]
                       if os.name == "nt" else [str(exe)])
            r = run(run_cmd, timeout=args.timeout)
        row = {
            "test": name,
            "compile_exit": c["exit"],
            "compile_stderr": c["stderr"],
            "run_exit": r["exit"] if r else None,
            "run_stdout": r["stdout"] if r else "",
            "run_stderr": r["stderr"] if r else "",
        }
        results.append(row)
        good = (row["compile_exit"] == 0 and row["run_exit"] == 0 and "PASS" in row["run_stdout"])
        ok = ok and good
        print(f"{name}: compile={row['compile_exit']} run={row['run_exit']} {'OK' if good else 'FAIL'}")
        if row["compile_stderr"]:
            print(row["compile_stderr"][:1000])
    report["tests"] = results
    report["status"] = "PASS" if ok else "FAIL"
    (build / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    if ok:
        wlm = wlm_dir / f"{MODULE_ID}.wlm"
        print(f"built {wlm} ({wlm.stat().st_size} B)")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
