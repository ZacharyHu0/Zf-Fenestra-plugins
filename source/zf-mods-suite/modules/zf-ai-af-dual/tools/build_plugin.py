#!/usr/bin/env python3
"""Build the zf-ai-af Fenestra v1.0 native v4 plugin (.wlm) for Zf C3.01.

Usage:
  python build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <dir>

Requires Python 3.11+, LLVM clang and ld.lld on PATH (or FENESTRA_CLANG / FENESTRA_LLD).
Output: <dir>/zf-ai-af.wlm + module.json + build_receipt.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"
UNITS = SRC / "units"

SCALAR_WRAPPERS = [
    "scalar_subject_policy_v2.c",
    "scalar_hook_b1_af_roi.c",
    "scalar_cv_thresh.c",
    "scalar_face_geom_v2.c",
    "scalar_ipu_oneshot_snap.c",
]
# v12: Wave2 / Core 2 HD feature units (including HD crop/FaceNP NEON) are
# excluded from the build; no SIMD wrapper is compiled.
SIMD_WRAPPERS = []

INCLUDE_DIRS = [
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


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path,
                    help="Path to Fenestra tag v1.0.0-zf-c301 source checkout")
    ap.add_argument("--output", required=True, type=Path,
                    help="Fresh output directory for zf-ai-af.wlm")
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--optimize", choices=("2", "s", "z"), default="s")
    ap.add_argument("--version", default="1.0.0")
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
        "--native", "--id", "zf-ai-af", "--target", "zf-c301",
        "--no-werror", "--optimize", args.optimize,
        "--version", args.version,
        "--output-dir", str(out_dir), "--overwrite",
    ]
    for d in INCLUDE_DIRS:
        cmd += ["--include-dir", str(d)]
    cmd += ["--source", str(SRC / "aiaf_core.c")]
    cmd += ["--source", str(SRC / "aiaf_compat.c")]
    cmd += ["--source", str(SRC / "aiaf_core_link.c")]
    cmd += ["--source", str(SRC / "zf_bridge.c")]
    cmd += ["--source", str(SRC / "zf_mmu_shadow.c")]
    cmd += ["--source", str(SRC / "zf_commit_trampoline.S")]
    cmd += ["--source", str(SRC / "zf_l4_trampoline.S")]
    for rel in SCALAR_WRAPPERS:
        cmd += ["--source", str(UNITS / rel)]

    env = os.environ.copy()
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=900, env=env)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-8000:])
        return p.returncode
    wlm = out_dir / "zf-ai-af.wlm"
    if not wlm.is_file():
        sys.stderr.write("builder succeeded but zf-ai-af.wlm not found\n")
        return 1
    module_json = out_dir / "module.json"
    receipt = {
        "schema": "zf-aiaf-build/v1",
        "module_id": "zf-ai-af",
        "target": "zf-c301",
        "wlm": str(wlm.resolve()),
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "source_hashes": {
            str(p2.relative_to(PLUGIN)).replace("\\", "/"): sha256(p2)
            for p2 in sorted((PLUGIN / "src").rglob("*")) if p2.is_file()
        },
        "builder": "Fenestra host/build_sdk_module.py",
        "builder_requires": {"tag": "v1.0.0-zf-c301",
                             "commit": "be60ed0cbd80f2053021be73543f084c648e437e"},
        "optional_capabilities": "none (v12 scalar-only: Wave2/Core2 units and SIMD wrappers removed)",
        "command": cmd,
    }
    if module_json.is_file():
        receipt["module_json"] = json.loads(module_json.read_text(encoding="utf-8"))
    (out_dir / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n",
                                                encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
