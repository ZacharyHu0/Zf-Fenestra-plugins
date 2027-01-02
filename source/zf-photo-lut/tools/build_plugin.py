#!/usr/bin/env python3
"""Portable builder for zf-photo-lut.wlm (Fenestra v1.0 native v4, Nikon Zf C3.01)."""
from __future__ import annotations
import argparse, hashlib, os, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
MOD_ROOT = HERE.parent
SRC_DIR = MOD_ROOT / 'src'

SCALAR_SOURCES = [
    SRC_DIR / 'zf_plugin_main.c', SRC_DIR / 'zf_plugin_menu.c',
    SRC_DIR / 'zf_photo_fx.c', SRC_DIR / 'zf_isp_mipu.c',
    SRC_DIR / 'zf_lut_osd.c', SRC_DIR / 'zf_osd_badge.c',
    SRC_DIR / 'zf_png_service.c', SRC_DIR / 'z8_lut_host.c',
    SRC_DIR / 'z8_lut_control.c', SRC_DIR / 'zf_fp_tramp.S', SRC_DIR / 'zf_lv_neon.S',
]
SIMD_SOURCES = [SRC_DIR / 'zf_mipu_fit.c', SRC_DIR / 'zf_photo_fx_kernel.c']

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--fenestra-root', type=Path, default=Path(os.environ.get('FENESTRA_ROOT', 'Fenestra')))
    ap.add_argument('--output-dir', type=Path, default=MOD_ROOT / 'build')
    args = ap.parse_args()
    builder = args.fenestra_root / 'host' / 'build_sdk_module.py'
    if not builder.is_file():
        raise FileNotFoundError(f'Missing Fenestra builder: {builder}')
    cmd = [sys.executable, str(builder), str(SRC_DIR / 'zf_fenestra_entry.c'), '--native',
           '--id', 'zf-photo-lut', '--target', 'zf-c301', '--optional', '0x400000',
           '--optimize', 's', '--no-werror', '--output-dir', str(args.output_dir),
           '--overwrite', '--include-dir', str(SRC_DIR)]
    for s in SCALAR_SOURCES:
        cmd += ['--source', str(s)]
    for s in SIMD_SOURCES:
        cmd += ['--simd-source', str(s)]
    res = subprocess.run(cmd, cwd=str(args.fenestra_root), capture_output=True, text=True, timeout=300)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    if res.returncode != 0:
        sys.stdout.write(res.stdout[-4000:])
        sys.stderr.write(res.stderr[-6000:])
        return res.returncode
    wlm = args.output_dir / 'zf-photo-lut.wlm'
    print(f'PASS {wlm} bytes={wlm.stat().st_size} sha256={hashlib.sha256(wlm.read_bytes()).hexdigest()}')
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
