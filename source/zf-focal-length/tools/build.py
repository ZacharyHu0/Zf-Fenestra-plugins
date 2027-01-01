#!/usr/bin/env python3
"""Build zf-focal-length (native v4, Fenestra v1.0, Nikon Zf C3.01).

Usage:
  python plugin/zf-focal-length/tools/build.py \
      --fenestra-src tmp/fp-src/fenestra-v1.0 \
      [--stock-eg tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin] \
      [--output build/zf-focal-length] [--skip-gen]
"""
from __future__ import annotations
import argparse, hashlib, json, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
ROOT = HERE.parent.parent
SRC = HERE / "src" / "v1.0"
ID = "zf-focal-length"
TARGET = "zf-c301"
REQUIRED = "0x3f0000"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", default=str(ROOT / "tmp/fp-src/fenestra-v1.0"))
    ap.add_argument("--stock-eg", default=str(ROOT / "tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin"))
    ap.add_argument("--output", default=str(HERE / "build" / ID))
    ap.add_argument("--skip-gen", action="store_true")
    ap.add_argument("--receipt", default=None)
    a = ap.parse_args()
    sdk = Path(a.fenestra_src).resolve()
    if not (sdk / "host" / "build_sdk_module.py").is_file():
        ap.error("Fenestra v1.0 builder not found: " + str(sdk / "host" / "build_sdk_module.py"))
    if not a.skip_gen:
        r = subprocess.run([sys.executable, str(HERE / "tools" / "gen_cave.py"),
                            "--stock-eg", a.stock_eg], cwd=ROOT)
        if r.returncode != 0:
            return r.returncode
    out = Path(a.output).resolve()
    cmd = [
        sys.executable, str(sdk / "host" / "build_sdk_module.py"), str(SRC / "zf_focal.c"),
        "--native", "--id", ID, "--target", TARGET, "--required", REQUIRED,
        "--optimize", "z", "--include-dir", str(SRC),
        "--output-dir", str(out), "--overwrite",
    ]
    print(" ".join(cmd))
    rc = subprocess.run(cmd, cwd=sdk)
    if rc.returncode != 0:
        return rc.returncode
    meta = json.loads((out / "module.json").read_text(encoding="utf-8"))
    wlm = out / (ID + ".wlm")
    receipt = {
        "wlm": str(wlm),
        "wlm_bytes": wlm.stat().st_size,
        "wlm_sha256": hashlib.sha256(wlm.read_bytes()).hexdigest(),
        "module": meta.get("modules", [meta])[0] if isinstance(meta.get("modules"), list) else meta.get("module"),
        "preflight": meta.get("preflight"),
    }
    if a.receipt:
        Path(a.receipt).parent.mkdir(parents=True, exist_ok=True)
        Path(a.receipt).write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2)[:2000])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
