#!/usr/bin/env python3
"""Build the zf-filmsim-hdf (FilmSim HDF) Fenestra v1.0 native v4 plugin (.wlm) for Zf C3.01.

Usage:
  python build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <dir>

Requires Python 3.11+, LLVM clang and ld.lld on PATH (or FENESTRA_CLANG / FENESTRA_LLD).
Output: <dir>/zf-filmsim-hdf.wlm + module.json + build_receipt.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"

SCALAR_Z8 = [
    "pipeline/z8_filmsim_pipeline.c",
    "pipeline/z8_filmsim_stage_hdf.c",
    "pipeline/z8_filmsim_stage_grain.c",
    "hdf/z8_hdf.c",
    "hdf/z8_hdf_kernels.c",
    "zf_grain/z8_zf_grain.c",
    "zf_grain/z8_zf_grain_kernels.c",
]
NEON_Z8 = [
    "pipeline/z8_filmsim_pipeline.c",
    "pipeline/z8_filmsim_stage_hdf.c",
    "pipeline/z8_filmsim_stage_grain.c",
    "hdf/z8_hdf.c",
    "hdf/z8_hdf_kernels.c",
    "zf_grain/z8_zf_grain.c",
    "zf_grain/z8_zf_grain_kernels.c",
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
                    help="Fresh output directory for zf-filmsim-hdf.wlm")
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--no-werror", action="store_true", default=True)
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
        "--native", "--id", "zf-filmsim-hdf", "--target", "zf-c301",
        "--no-werror", "--optimize", "2",
        "--optional", "0x400000",
        "--output-dir", str(out_dir), "--overwrite",
    ]
    include_dirs = [
        SRC,
        SRC / "z8core" / "include",
        SRC / "z8core" / "hdf",
        SRC / "z8core" / "zf_grain",
        SRC / "z8core" / "pipeline",
        SRC / "z8core_neon" / "include",
        SRC / "z8core_neon" / "hdf",
        SRC / "z8core_neon" / "zf_grain",
        SRC / "z8core_neon" / "pipeline",
    ]
    for d in include_dirs:
        cmd += ["--include-dir", str(d)]
    cmd += ["--source", str(SRC / "filmhdf_core.c")]
    for rel in SCALAR_Z8:
        cmd += ["--source", str(SRC / "z8core" / rel)]
    cmd += ["--simd-source", str(SRC / "filmhdf_apply_neon.c")]
    for rel in NEON_Z8:
        cmd += ["--simd-source", str(SRC / "z8core_neon" / rel)]

    env = os.environ.copy()
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=600, env=env)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-6000:])
        return p.returncode
    wlm = out_dir / "zf-filmsim-hdf.wlm"
    if not wlm.is_file():
        sys.stderr.write("builder succeeded but zf-filmsim-hdf.wlm not found\n")
        return 1
    module_json = out_dir / "module.json"
    display_cmd = ["python"]
    for part in cmd[1:]:
        if part == str(builder):
            display_cmd.append("host/build_sdk_module.py")
        elif part == str(SRC) or part.startswith(str(SRC) + os.sep):
            display_cmd.append("<source>/src" + part[len(str(SRC)):].replace(os.sep, "/"))
        elif part == str(out_dir):
            display_cmd.append("<output>")
        else:
            display_cmd.append(part)
    receipt = {
        "schema": "zf-filmsim-hdf-build/v1",
        "module_id": "zf-filmsim-hdf",
        "target": "zf-c301",
        "wlm": wlm.name,
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "source_hashes": {
            str(p.relative_to(SRC)): sha256(p)
            for p in sorted(SRC.rglob("*")) if p.is_file()
        },
        "builder": "Fenestra host/build_sdk_module.py",
        "builder_requires": {"tag": "v1.0.0-zf-c301",
                             "commit": "be60ed0cbd80f2053021be73543f084c648e437e"},
        "optional_capabilities": "0x400000 (FX_SDK_SIMD for NEON path; scalar fallback always present)",
        "command": display_cmd,
    }
    if module_json.is_file():
        receipt["module_json"] = json.loads(module_json.read_text(encoding="utf-8"))
    (out_dir / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
