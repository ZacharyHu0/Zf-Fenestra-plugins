#!/usr/bin/env python3
"""Generate & statically verify optional standalone zfm_aiaf module (51-ai-af):
  build/optional/zfm_aiaf/zfm_aiaf.wlm + build/optional/zfm_aiaf.zfp

A/B alternative to upstream zf-ai-af.wlm (MUTUALLY EXCLUSIVE!).
Requires zfm_af (50-face-priority) to be loaded; enforced at runtime by ZFM_AIAF_GUARDS.
Zero XIP shadow pages (X=0), 0 B General Heap, clean FX_RESIDENT_SHUTDOWN rollback.
"""
from __future__ import annotations

import hashlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SUITE = Path("<workspace>/fenestra-zf-suite")
OUT_ROOT = SUITE / "build" / "optional"
PIN_DIR = OUT_ROOT / "pins"
P3_DIR = SUITE / "build" / "phase3"
PACK_MOD = SUITE / "modules" / "zf-mods-pack"
COMMON_MOD = SUITE / "modules" / "zf-mods-common"
ZFLUT_PATCH_H = SUITE / "modules" / "zf-photo-lut" / "src" / "zf_lut_patch_table.h"
FEN_ROOT = Path(
    "<home>/.gemini/antigravity/brain/"
    "de7912e4-1660-4bde-bb46-1c4a2a02fb7d/scratch/Fenestra-core/ZacharyHu0-Fenestra-7df804a"
)

sys.path.insert(0, str(SUITE / "tools"))
import gen_phase2_packs as g2
import gen_phase3_pack as g3

ZF_C301_SHA = bytes.fromhex("6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08")


def sha256(b: bytes) -> bytes:
    return hashlib.sha256(b).digest()


def build_wlm(mod_id: str, entry_c: Path, include_dirs: list[Path], opt: str = "z") -> Path:
    out_dir = OUT_ROOT / mod_id
    with tempfile.TemporaryDirectory(prefix=f"zfb_{mod_id}_") as td:
        tmp_out = Path(td) / mod_id
        cmd = [
            sys.executable,
            str(FEN_ROOT / "host" / "build_sdk_module.py"),
            str(entry_c),
            "--source", str(COMMON_MOD / "src" / "zfm_stream.c"),
            "--native",
            "--id", mod_id,
            "--target", "zf-c301",
            "--required", "0x3f0000",
            "--optimize", opt,
            "--output-dir", str(tmp_out),
            "--overwrite",
        ]
        for inc in include_dirs:
            cmd += ["--include-dir", str(inc)]
        res = subprocess.run(cmd, cwd=str(FEN_ROOT), capture_output=True, text=True, timeout=180)
        if res.returncode != 0:
            sys.stdout.write(res.stdout[-3000:])
            sys.stderr.write(res.stderr[-4000:])
            raise RuntimeError(f"build_sdk_module failed for {mod_id}")
        if out_dir.exists():
            shutil.rmtree(out_dir)
        out_dir.mkdir(parents=True, exist_ok=True)
        for src in tmp_out.iterdir():
            if src.is_file():
                shutil.copyfile(src, out_dir / src.name)
    wlm = out_dir / f"{mod_id}.wlm"
    print(f"[wlm] {wlm.name:14s}: {wlm.stat().st_size:6d} B sha256={sha256(wlm.read_bytes()).hex()[:16]}")
    return wlm


def main() -> int:
    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    PIN_DIR.mkdir(parents=True, exist_ok=True)
    stock_eg = g2.STOCK_EG_PATH.read_bytes()
    assert len(stock_eg) == 79144343

    # Build global ownership map across Phase 2 + Phase 3 + Phase 4 + zflut + Fenestra Core
    owned, _ = g3.load_p2_owned()
    raw_vid = (P3_DIR / "zfm_vid.zfp").read_bytes()
    _, _, rcnt = struct.unpack_from("<4sII", raw_vid, 0)
    pos = 64
    for _ in range(rcnt):
        va, ln, _ = struct.unpack_from("<QII", raw_vid, pos)
        pos += 80 + ln
        owned[va] = (va + ln, "zfm_vid")
    for va in (0x40C932F4, 0x40C9BE20, 0x40C9C170):
        owned[va] = (va + 4, "zfm_afm")
    h_txt = ZFLUT_PATCH_H.read_text(encoding="utf-8")
    for x in re.findall(r"UINT64_C\((0x[0-9a-fA-F]+)\)", h_txt):
        va = int(x, 16)
        if 0x40000000 <= va < 0x45000000:
            owned[va] = (va + 4, "zflut")
    for pva in (0x40338EE8, 0x403E42B4, 0x40D65E7C):
        owned[pva] = (pva + 4, "fenestra-core")

    spans = g2.decode_feature_spans(stock_eg, "51-ai-af")
    assert len(spans) == 30, f"expected 30 spans, got {len(spans)}"

    classified = []
    for va, orig, new in spans:
        ln = len(new)
        assert va >= 0x40200000, f"low va {va:#x}"
        for i in range(0, ln - 3, 4):
            wd = struct.unpack_from("<I", new, i)[0]
            assert g3.zone_delta_for(wd) is None, f"reloc-zone u32 ref at {va+i:#x}: {wd:#x}"
        for i in range(0, ln - 7, 4):
            q = struct.unpack_from("<Q", new, i)[0]
            assert g3.zone_delta_for(q) is None, f"reloc-zone u64 ref at {va+i:#x}: {q:#x}"
        hits = [nm for ova, (oend, nm) in owned.items() if ova < va + ln and va < oend]
        assert not hits, f"overlap at {va:#x}+{ln}: {hits}"
        classified.append((g2.classify_va(va, ln), va, orig, new))

    classified.sort(key=lambda t: (t[0], t[1]))
    counts = {1: 0, 2: 0, 3: 0, 4: 0}
    rb_bytes = 0
    body = bytearray()
    for kind, va, orig, new in classified:
        counts[kind] += 1
        if kind in (3, 4):
            rb_bytes += len(new)
        body += struct.pack("<QII32s32s", va, len(new), kind, sha256(orig), sha256(new))
        body += new

    assert counts[1] == 13 and counts[2] == 0 and counts[3] == 14 and counts[4] == 3, counts
    rb_slots = counts[3] + counts[4]
    assert rb_slots <= 32 and rb_bytes <= 512, (rb_slots, rb_bytes)

    hdr = struct.pack(
        "<4sIIIIIII32s",
        b"ZFP1", 1, len(classified),
        counts[1], counts[2], counts[3], counts[4],
        rb_bytes, ZF_C301_SHA,
    )
    blob = hdr + bytes(body)
    digest = sha256(blob)
    zfp_path = OUT_ROOT / "zfm_aiaf.zfp"
    zfp_path.write_bytes(blob)
    print(
        f"[zfp] zfm_aiaf.zfp: {len(blob):6d} B | n={len(classified)} "
        f"C={counts[1]} X={counts[2]} D={counts[3]} L={counts[4]} "
        f"| rb={rb_slots} slots/{rb_bytes}B sha256={digest.hex()[:16]}"
    )

    pin_txt = "\n".join([
        "/* Auto-generated by fenestra-zf-suite/tools/gen_aiaf_opt.py */",
        "#ifndef ZFP_PIN_ZFM_AIAF_H",
        "#define ZFP_PIN_ZFM_AIAF_H",
        "#include <stdint.h>",
        '#define ZFP_FILENAME "zfm_aiaf.zfp"',
        f"#define ZFP_FILE_BYTES {len(blob)}u",
        f"#define ZFP_RB_SLOTS   {rb_slots}u",
        f"#define ZFP_RB_BYTES   {rb_bytes}u",
        f"static const uint8_t k_zfp_sha256[32] = {{ {', '.join(f'0x{b:02x}' for b in digest)} }};",
        "#endif",
        "",
    ])
    (PIN_DIR / "zfp_pin_zfm_aiaf.h").write_text(pin_txt, encoding="ascii")

    build_wlm("zfm_aiaf", PACK_MOD / "src" / "zfm_aiaf.c", [PACK_MOD / "src", COMMON_MOD / "include", PIN_DIR])
    print("OPTIONAL_AIAF_BUILT_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
