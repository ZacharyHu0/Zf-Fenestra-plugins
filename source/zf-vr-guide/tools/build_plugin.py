#!/usr/bin/env python3
"""Build zf-vr-guide (Fenestra v1.0 native v4, target zf-c301).

Usage:
  python plugin/zf-vr-guide/tools/build_plugin.py \
      --fenestra-src tmp/fp-src/fenestra-v1.0 \
      --output tmp/zf-vr-guide-build/v1 --version 1.0.0 [--overwrite]
"""
from __future__ import annotations
import argparse, hashlib, json, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"

def sha256(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--optimize", choices=("2", "s", "z"), default="s")
    ap.add_argument("--version", default="1.0.0")
    a = ap.parse_args(argv)
    fen = a.fenestra_src.resolve()
    out = a.output.resolve()
    builder = fen / "host" / "build_sdk_module.py"
    if not builder.is_file():
        ap.error(f"Fenestra builder not found: {builder}")
    if out.exists() and any(out.iterdir()) and not a.overwrite:
        ap.error(f"output directory exists and is not empty: {out}")
    cmd = [
        sys.executable, str(builder), str(SRC / "fenestra_native.c"),
        "--native", "--id", "zf-vr-guide", "--target", "zf-c301",
        "--no-werror", "--optimize", a.optimize, "--version", a.version,
        "--output-dir", str(out), "--overwrite",
        "--include-dir", str(SRC),
        "--source", str(SRC / "vrguide_core.c"),
        "--source", str(SRC / "vrguide_sha256.c"),
        "--source", str(SRC / "vrguide_gates.S"),
    ]
    p = subprocess.run(cmd, cwd=str(fen), capture_output=True, text=True, timeout=900)
    out.mkdir(parents=True, exist_ok=True)
    (out / "build.stdout.txt").write_text(p.stdout, encoding="utf-8")
    (out / "build.stderr.txt").write_text(p.stderr, encoding="utf-8")
    if p.returncode != 0:
        sys.stderr.write(p.stdout[-4000:] + p.stderr[-8000:])
        return p.returncode
    wlm = out / "zf-vr-guide.wlm"
    if not wlm.is_file():
        sys.stderr.write("builder succeeded but zf-vr-guide.wlm missing\n")
        return 1
    receipt = {
        "schema": "zf-vr-guide-build/v1",
        "module_id": "zf-vr-guide",
        "card_filename": "zf-vr-guide.wlm",
        "version": a.version,
        "target": "zf-c301",
        "scope": "Handheld Guide port (box+dot scene overlay, VR hold-centre/slow-drift chip params, Sport->Normal and pixel-shift exposure command rewrite, ACC service-request acceptance patch, PSL/PSF patches, long-exposure screen blank suppression); no pixel-shift monitor-off/on screen-keep hook in v1; unverified on camera",
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": sha256(wlm),
        "source_hashes": {str(p2.relative_to(PLUGIN)).replace("\\", "/"): sha256(p2)
                          for p2 in sorted(SRC.rglob("*")) if p2.is_file()},
        "builder": "Fenestra host/build_sdk_module.py",
        "builder_requires": {"tag": "v1.0.0-zf-c301",
                             "commit": "be60ed0cbd80f2053021be73543f084c648e437e"},
    }
    mj = out / "module.json"
    if mj.is_file():
        receipt["module_json"] = json.loads(mj.read_text(encoding="utf-8"))
    (out / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {wlm} {wlm.stat().st_size} bytes sha256={receipt['wlm_sha256']}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
