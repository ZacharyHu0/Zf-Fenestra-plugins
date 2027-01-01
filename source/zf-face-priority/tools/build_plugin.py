#!/usr/bin/env python3
"""Build the Face Priority Fenestra v1.0 native v4 plugin (.wlm) for Zf C3.01.

Usage:
  python build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <dir>

Requires Python 3.11+, LLVM clang and ld.lld on PATH (or FENESTRA_CLANG / FENESTRA_LLD).
Output: <dir>/faceprio.wlm + module.json + build_receipt.json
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
    "scalar_p0_reid_body_fsm.c",
    "scalar_z8_face_vault.c",
    "scalar_p0_vault_auto_migrate.c",
    "scalar_z8_reid_engine.c",
    "scalar_z8_nv12_crop.c",
    "scalar_z8_a1a_reid.c",
    "scalar_z8_land5_int8.c",
    "scalar_z8_sim_align.c",
    "scalar_z8_bodynp_runtime.c",
    "scalar_z8_face_geom_v2.c",
    "scalar_z8_facenp_runtime.c",
]
SIMD_WRAPPERS = [
    "simd_z8_reid_neon_kernels.c",
    "simd_z8_facenp_v3_stem_neon.c",
    "simd_z8_a1a_neon.c",
    "simd_z8_land5_neon.c",
    "simd_z8_bodynp_neon.c",
    "simd_z8_facenp_neon.c",
]

INCLUDE_DIRS = [
    SRC,
    SRC / "compat",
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
                    help="Fresh output directory for faceprio.wlm")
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
        "--native", "--id", "faceprio", "--target", "zf-c301",
        "--no-werror", "--optimize", args.optimize,
        "--optional", "0x400000",
        "--version", args.version,
        "--output-dir", str(out_dir), "--overwrite",
    ]
    for d in INCLUDE_DIRS:
        cmd += ["--include-dir", str(d)]
    cmd += ["--source", str(SRC / "faceprio_core.c")]
    cmd += ["--source", str(SRC / "faceprio_core_link.c")]
    cmd += ["--source", str(SRC / "zf_bridge.c")]
    cmd += ["--source", str(SRC / "zf_box.c")]
    cmd += ["--source", str(SRC / "zf_box_io.c")]
    cmd += ["--source", str(SRC / "zf_card_io.c")]
    cmd += ["--source", str(SRC / "zf_face_gallery.c")]
    cmd += ["--source", str(SRC / "zf_face_img.c")]
    cmd += ["--source", str(SRC / "zf_face_engine.c")]
    cmd += ["--source", str(SRC / "zf_face_view.c")]
    cmd += ["--source", str(SRC / "zf_frame.c")]
    cmd += ["--source", str(SRC / "zf_frame_io.c")]
    cmd += ["--source", str(SRC / "zf_reid.c")]
    for rel in SCALAR_WRAPPERS:
        cmd += ["--source", str(UNITS / rel)]
    for rel in SIMD_WRAPPERS:
        cmd += ["--simd-source", str(UNITS / rel)]

    env = os.environ.copy()
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=900, env=env)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-8000:])
        return p.returncode
    wlm = out_dir / "faceprio.wlm"
    if not wlm.is_file():
        sys.stderr.write("builder succeeded but faceprio.wlm not found\n")
        return 1
    module_json = out_dir / "module.json"
    receipt = {
        "schema": "zf-faceprio-build/v1",
        "module_id": "faceprio",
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
        "optional_capabilities": "0x400000 (FX_SDK_SIMD for NEON path; scalar fallback present)",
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
