#!/usr/bin/env python3
"""Build the zfvpmods Fenestra v1.0 native v4 module (.wlm) for Zf C3.01.

Usage:
  python build_plugin.py [--variant full|t1|t2|t3] [--fenestra-src ...]
                         [--output <dir>] [--overwrite]

Variants (staged diagnostics, each uses a distinct module id / card filename / UI tag):
  full : zfvpmods.wlm  full v2 self-apply (default)
  t1   : zfvpleaf.wlm  leaf no-op page_replace (11 blank + 3 existing pages, identical content)
  t2   : zfvpsplt.wlm  split no-op page_replace (54 XIP pages unchanged; 9 x 2MB block splits)
  t3   : zfvpdly.wlm   full v2 but task starts 15000 ms after entry (timing test)
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
ROOT = PLUGIN.parents[1]
SRC = PLUGIN / "src"

SOURCES = ["zfvp_policy.c", "zfvp_sha256.c"]
NORS = ["zfvpmods-shared.nor", "zfvpmods-video.nor", "zfvpmods-photo.nor"]
TARGET = "zf-c301"

VARIANTS = {
    "full": dict(id="zfvpmods", mode=0, ui="2.5.0", delay=300, xip=False, build_mode="full"),
    "t1": dict(id="zfvpleaf", mode=1, ui="2.0.0-t1-leaf", delay=300, xip=False, build_mode="diag"),
    "t2": dict(id="zfvpsplt", mode=2, ui="2.0.0-t2-split", delay=300, xip=True, build_mode="diag"),
    "t3": dict(id="zfvpdly", mode=0, ui="2.0.0-t3-full-d15", delay=15000, xip=False, build_mode="full"),
}

XIP_BLOCKS = {0x42800000, 0x42A00000, 0x42C00000, 0x43600000, 0x43800000,
              0x43A00000, 0x43C00000, 0x43E00000, 0x44600000}


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def xip_page_list(assets_dir: Path) -> list[int]:
    """Unique 4 KiB XIP (flash-identity) pages touched by SOLID entries (expected 54)."""
    pages = set()
    hdr = struct.Struct("<4s3I32s32sQII")
    ent = struct.Struct("<QQII32sQ")
    for name in NORS:
        blob = (assets_dir / name).read_bytes()
        magic, ver, hb, flags, tgt, psha, fbytes, count, resv = hdr.unpack_from(blob, 0)
        assert magic == b"FNOR" and hb == 96
        for i in range(count):
            noff, poff, nb, ef, osha, r = ent.unpack_from(blob, hb + i * 64)
            if ef & 2:
                continue
            va = 0x40000000 + noff
            if (va & ~0x1FFFFF) in XIP_BLOCKS:
                pages.add(va & ~0xFFF)
    return sorted(pages)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--variant", choices=tuple(VARIANTS), default="full")
    ap.add_argument("--fenestra-src", type=Path,
                    default=ROOT / "tmp/zf-c64-slots-work/fenestra-v1",
                    help="Fenestra tag v1.0.0-zf-c301 checkout")
    ap.add_argument("--output", type=Path, default=PLUGIN / "build" / "module",
                    help="Output directory for the .wlm")
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--assets-dir", type=Path, default=PLUGIN / "build" / "v1")
    args = ap.parse_args(argv)

    cfg = VARIANTS[args.variant]
    module_id = cfg["id"]
    fen = args.fenestra_src.resolve()
    out_dir = args.output.resolve()
    builder = fen / "host" / "build_sdk_module.py"
    if not builder.is_file():
        ap.error(f"Fenestra builder not found: {builder}")
    if out_dir.exists() and any(out_dir.iterdir()) and not args.overwrite:
        ap.error(f"output directory exists and is not empty: {out_dir}")

    assets_dir = args.assets_dir.resolve()
    pages = xip_page_list(assets_dir) if cfg["xip"] else []
    if cfg["xip"]:
        assert len(pages) == 54, len(pages)

    src_dir = out_dir.parent / f"src_{args.variant}"
    if src_dir.exists():
        shutil.rmtree(src_dir)
    src_dir.mkdir(parents=True)
    for f in sorted(SRC.iterdir()):
        if f.is_file():
            shutil.copy2(f, src_dir / f.name)
    # The page-patch / shadow-page tables come from the generated asset header, never a stale src copy.
    gen_header = assets_dir / "shadow_pages.h"
    if not gen_header.is_file():
        ap.error(f"generated shadow_pages.h not found in assets dir: {gen_header}")
    shutil.copy2(gen_header, src_dir / "shadow_pages.h")
    page_lits = ",".join(f"UINT64_C(0x{v:x})" for v in pages) if pages else "0u"
    (src_dir / "zfvp_testcfg.h").write_text(
        "#ifndef ZFVP_TESTCFG_H\n#define ZFVP_TESTCFG_H\n"
        f"#define ZFVP_TEST_MODE {cfg['mode']}u\n"
        f'#define ZFVP_UI_VERSION "{cfg["ui"]}"\n'
        f"#define ZFVP_TASK_DELAY_MS {cfg['delay']}u\n"
        f"#define ZFVP_TEST_XIP_PAGE_COUNT {len(pages)}u\n"
        f"static const uint64_t k_test_xip_pages[{max(1, len(pages))}] = {{ {page_lits} }};\n"
        "#endif\n", encoding="utf-8")

    cmd = [
        sys.executable, str(builder), str(src_dir / "fenestra_native.c"),
        "--native", "--id", module_id, "--target", TARGET,
        "--no-werror", "--optimize", "s", "--version", "2.0.0",
    ]
    cmd += ["--include-dir", str(src_dir)]
    for rel in SOURCES:
        cmd += ["--source", str(src_dir / rel)]
    cmd += ["--output-dir", str(out_dir), "--overwrite"]

    env = os.environ.copy()
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=600, env=env)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out_dir / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-8000:])
        return p.returncode
    wlm = out_dir / f"{module_id}.wlm"
    if not wlm.is_file():
        sys.stderr.write(f"builder succeeded but {wlm.name} not found\n")
        return 1
    module_json = out_dir / "module.json"
    receipt = {
        "schema": "zf-vpmods-build/v2",
        "variant": args.variant,
        "module_id": module_id,
        "ui_version": cfg["ui"],
        "test_mode": cfg["mode"],
        "task_delay_ms": cfg["delay"],
        "xip_test_page_count": len(pages),
        "target": TARGET,
        "wlm": str(wlm.resolve()),
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "build_mode": cfg["build_mode"],
        "self_apply": True,
        "nor_declared": [],
        "nor_assets": NORS,
        "assets_dir": str(assets_dir),
        "nor_sha256": {n: sha256(assets_dir / n) for n in NORS if (assets_dir / n).is_file()},
        "source_hashes": {
            f.name: sha256(f) for f in sorted(src_dir.iterdir()) if f.is_file()
        },
        "builder": "Fenestra host/build_sdk_module.py",
        "builder_requires": {"tag": "v1.0.0-zf-c301",
                             "commit": "be60ed0cbd80f2053021be73543f084c648e437e"},
        "command": [c if not str(c).startswith(str(src_dir)) else str(c).replace(str(src_dir), str(SRC)) for c in cmd],
    }
    if module_json.is_file():
        receipt["module_json"] = json.loads(module_json.read_text(encoding="utf-8"))
    (out_dir / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
