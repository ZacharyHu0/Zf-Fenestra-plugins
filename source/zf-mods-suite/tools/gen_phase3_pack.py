#!/usr/bin/env python3
"""Generate & validate Phase 3 Fenestra streaming ZFP1 pack + native v4 .wlm:
  zfm_vid.wlm + zfm_vid.zfp
    (10-video-core, 11-nraw, 12-open-gate, 13-prores, 14-video-quality,
     15-log, 16-image-area [minus 48B 0x40961590 helper owned by zfbridge],
     21-desqueeze, 23-log-nr, 34-5k4, 46-vertical-video [plus 0xa028ec750])

Relocates all 35 <0x40200000 records cleanly into unused cave DDR 0x40A18000..0x40A30000:
  - 15-log + 23-log-nr: 0x40198000..0x4019BF00 (+0x880000 -> 0x40A18000..0x40A1BF00)
  - 11-nraw:            0x401E8000..0x401EA000 (+0x840000 -> 0x40A28000..0x40A2A000)
  - 13-prores:          0x401EE540..0x401EF060 (+0x840000 -> 0x40A2E540..0x40A2F060)

Splits all LIVE_DATA records into minimal changed-only byte runs to avoid touching
RTOS-mutated runtime fields (e.g. 0xa028290a0 offsets 28/60/92/108).
Strictly offline, 0 B General Heap, zero camera/SD writes.
"""
from __future__ import annotations

import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SUITE = Path("<workspace>/fenestra-zf-suite")
P2_DIR = SUITE / "build" / "phase2"
OUT_ROOT = SUITE / "build" / "phase3"
PIN_DIR = OUT_ROOT / "pins"
ZFMODS_LIB = Path(
    "<home>/.gemini/antigravity/brain/"
    "de7912e4-1660-4bde-bb46-1c4a2a02fb7d/scratch/zf-mods-upstream/QHXWL-zf-mods-1539d14/scripts/library"
)
FEATS = ZFMODS_LIB / "features"
FEN_ROOT = Path(
    "<home>/.gemini/antigravity/brain/"
    "de7912e4-1660-4bde-bb46-1c4a2a02fb7d/scratch/Fenestra-core/ZacharyHu0-Fenestra-7df804a"
)
STOCK_EG_PATH = Path("<ZF_EG_BIN>")
ZFLUT_PATCH_H = SUITE / "modules" / "zf-photo-lut" / "src" / "zf_lut_patch_table.h"
PACK_MOD = SUITE / "modules" / "zf-mods-pack"
COMMON_MOD = SUITE / "modules" / "zf-mods-common"

ZF_C301_SHA = bytes.fromhex("6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08")
LIVE_DATA_MIN = 0xA00000000
ZFP_CAVE_LO = 0x408D3EF0
ZFP_CAVE_HI = 0x40C00000
ZFP_XIP_MIN = 0x41300000

ZFP_KIND_CAVE = 1
ZFP_KIND_XIP = 2
ZFP_KIND_DDR = 3
ZFP_KIND_LIVE = 4

RELOC_ZONES = [
    (0x40198000, 0x4019BF00, 0x880000),  # 15-log + 23-log-nr
    (0x401E8000, 0x401EA000, 0x840000),  # 11-nraw
    (0x401EE540, 0x401EF060, 0x840000),  # 13-prores
]

CODE_RELOC_VAS = {
    0x401E8000, 0x401EE540,
    0x40198000, 0x4019B400, 0x4019B980, 0x4019BC00, 0x4019BE00,
}
PTR_TABLE_VAS = {
    0x40199D30: 2,
    0x4019B360: 4,
    0x4019B3A0: 2,
}

P3_FEATURES = (
    "10-video-core", "11-nraw", "12-open-gate", "13-prores",
    "14-video-quality", "15-log", "16-image-area", "21-desqueeze",
    "23-log-nr", "34-5k4", "46-vertical-video",
)

sys.path.insert(0, str(ZFMODS_LIB))
import zflib


def sha256(b: bytes) -> bytes:
    return hashlib.sha256(b).digest()


def enc_b(pc: int, target: int, link: bool = False) -> int:
    delta = target - pc
    assert delta % 4 == 0, f"unaligned branch {pc:#x} -> {target:#x}"
    assert -(1 << 27) <= delta < (1 << 27), f"branch out of range {pc:#x} -> {target:#x}"
    imm26 = (delta // 4) & 0x03FFFFFF
    return (0x94000000 if link else 0x14000000) | imm26


def zone_delta_for(addr: int) -> int | None:
    for lo, hi, delta in RELOC_ZONES:
        if lo <= addr < hi:
            return delta
    return None


def decode_feature_spans(stock_eg: bytes, fid: str) -> list[tuple[int, bytes, bytes]]:
    d = json.loads((FEATS / f"{fid}.json").read_text(encoding="utf-8"))
    out = bytearray(stock_eg)
    written = bytearray(len(stock_eg))
    zflib.apply_feature(stock_eg, out, d, written)
    spans = []
    for where, length, _old_sha, _ops in d["records"]:
        va = int(where, 16)
        off = zflib.off(va)
        orig = stock_eg[off:off + length]
        new = bytes(out[off:off + length])
        if new == orig:
            continue
        spans.append((va, orig, new))
    return spans


def exclude_range(spans: list[tuple[int, bytes, bytes]], ex_lo: int, ex_hi: int) -> list[tuple[int, bytes, bytes]]:
    out = []
    removed = 0
    for va, orig, new in spans:
        end = va + len(new)
        if end <= ex_lo or va >= ex_hi:
            out.append((va, orig, new))
            continue
        removed += min(end, ex_hi) - max(va, ex_lo)
        if va < ex_lo:
            cut = ex_lo - va
            out.append((va, orig[:cut], new[:cut]))
        if end > ex_hi:
            cut = ex_hi - va
            out.append((ex_hi, orig[cut:], new[cut:]))
    assert removed == (ex_hi - ex_lo), f"expected to remove {ex_hi - ex_lo} B, removed {removed}"
    print(f"[p3] excluded {removed} B helper [{ex_lo:#x}..{ex_hi:#x}) (owned by zfbridge)")
    return out


def relocate_span(stock_eg: bytes, fid: str, va: int, orig: bytes, new: bytes, stats: dict[str, int]) -> tuple[int, bytes, bytes]:
    buf = bytearray(new)
    ln = len(buf)
    zd = zone_delta_for(va)

    if zd is not None:
        # Low (<0x40200000) record being relocated into cave DDR
        assert va + ln <= 0x40200000, f"{fid}: partial low span {va:#x}+{ln}"
        new_va = va + zd
        assert ZFP_CAVE_LO <= new_va and new_va + ln <= ZFP_CAVE_HI
        new_orig = stock_eg[zflib.off(new_va):zflib.off(new_va) + ln]
        assert new_orig == b"\x00" * ln, f"{fid}: relocated target {new_va:#x}+{ln} is non-zero in stock eg.bin!"

        if va in CODE_RELOC_VAS:
            # 1. Collect all LDR literal target addresses inside [va, va+ln)
            lit_addrs: set[int] = set()
            for i in range(0, ln - 3, 4):
                wd = struct.unpack_from("<I", buf, i)[0]
                if (wd & 0x3B000000) == 0x18000000:
                    imm19 = (wd >> 5) & 0x7FFFF
                    if imm19 & (1 << 18):
                        imm19 -= (1 << 19)
                    tgt = va + i + imm19 * 4
                    if va <= tgt < va + ln:
                        lit_addrs.add(tgt)
            # 2. Shift 64-bit aligned pointers (hi32==0, lo32 in RELOC_ZONES)
            shifted_ptrs: set[int] = set()
            for i in range(0, ln - 7, 4):
                q = struct.unpack_from("<Q", buf, i)[0]
                pd = zone_delta_for(q)
                if pd is not None:
                    struct.pack_into("<Q", buf, i, q + pd)
                    shifted_ptrs.add(va + i)
                    shifted_ptrs.add(va + i + 4)
                    stats["in_code_ptrs"] += 1
            # 3. Re-encode outgoing B/BL whose target is OUTSIDE this span's RELOC_ZONE
            #    (and skip words inside LDR literal pools or shifted pointers).
            #    For B/BL whose target IS in a DIFFERENT RELOC_ZONE, shift delta accordingly.
            for i in range(0, ln - 3, 4):
                cur_a = va + i
                if cur_a in lit_addrs or cur_a in shifted_ptrs:
                    continue
                wd = struct.unpack_from("<I", buf, i)[0]
                if (wd & 0x7C000000) == 0x14000000:
                    imm = (wd & 0x03FFFFFF) - (1 << 26) if (wd & (1 << 25)) else (wd & 0x03FFFFFF)
                    tgt = cur_a + imm * 4
                    tzd = zone_delta_for(tgt)
                    if tzd == zd:
                        # Same zone: uniform shift preserves relative offset!
                        continue
                    is_bl = bool(wd & 0x80000000)
                    new_tgt = (tgt + tzd) if (tzd is not None) else tgt
                    # Sanity: skip PNG/data false positives that aren't valid code targets
                    if not (0x40200000 <= new_tgt < 0x41300000):
                        raise AssertionError(f"{fid}: unexpected B/BL {cur_a:#x} -> {tgt:#x} (new {new_tgt:#x})")
                    struct.pack_into("<I", buf, i, enc_b(new_va + i, new_tgt, link=is_bl))
                    stats["out_brs"] += 1
        elif va in PTR_TABLE_VAS:
            cnt = 0
            for i in range(0, ln - 7, 4):
                q = struct.unpack_from("<Q", buf, i)[0]
                pd = zone_delta_for(q)
                if pd is not None:
                    struct.pack_into("<Q", buf, i, q + pd)
                    cnt += 1
            assert cnt == PTR_TABLE_VAS[va], f"{va:#x}: shifted {cnt} ptrs != expected {PTR_TABLE_VAS[va]}"
            stats["tbl_ptrs"] += cnt
        stats["low_moved"] += 1
        return new_va, new_orig, bytes(buf)

    # Normal (>= 0x40200000) record: patch any refs pointing INTO a RELOC_ZONE
    is_live = va >= LIVE_DATA_MIN
    if not is_live:
        for i in range(0, ln - 3, 4):
            cur_a = va + i
            wd = struct.unpack_from("<I", buf, i)[0]
            # Exact fix for 15-log 0x410E5808: movk w12, #0x4019, lsl #16 -> #0x40a1
            if cur_a == 0x410E5808:
                assert wd == 0x72A8032C, f"unexpected word at 0x410e5808: {wd:#010x}"
                struct.pack_into("<I", buf, i, 0x72A8142C)
                stats["movk_fixed"] += 1
                continue
            if (wd & 0x7C000000) == 0x14000000:
                imm = (wd & 0x03FFFFFF) - (1 << 26) if (wd & (1 << 25)) else (wd & 0x03FFFFFF)
                tgt = cur_a + imm * 4
                tzd = zone_delta_for(tgt)
                if tzd is not None:
                    is_bl = bool(wd & 0x80000000)
                    struct.pack_into("<I", buf, i, enc_b(cur_a, tgt + tzd, link=is_bl))
                    stats["hi_brs"] += 1
    # Shift any 64-bit aligned pointers (hi32==0, lo32 in RELOC_ZONES)
    for i in range(0, ln - 7, 4):
        q = struct.unpack_from("<Q", buf, i)[0]
        pd = zone_delta_for(q)
        if pd is not None:
            struct.pack_into("<Q", buf, i, q + pd)
            stats["hi_ptrs"] += 1
    return va, orig, bytes(buf)


def split_minimal_live(spans: list[tuple[int, bytes, bytes]]) -> list[tuple[int, bytes, bytes]]:
    out = []
    for va, orig, new in spans:
        if va < LIVE_DATA_MIN:
            out.append((va, orig, new))
            continue
        ln = len(new)
        i = 0
        while i < ln:
            while i < ln and orig[i] == new[i]:
                i += 1
            if i >= ln:
                break
            j = i
            while j < ln and orig[j] != new[j]:
                j += 1
            out.append((va + i, orig[i:j], new[i:j]))
            i = j
    return out


def classify_va(va: int, ln: int) -> int:
    if va >= LIVE_DATA_MIN:
        return ZFP_KIND_LIVE
    if ZFP_CAVE_LO <= va and va + ln <= ZFP_CAVE_HI:
        return ZFP_KIND_CAVE
    if va >= ZFP_XIP_MIN:
        assert va + ln <= 0x448D7000, f"XIP span out of bounds: {va:#x}+{ln}"
        return ZFP_KIND_XIP
    assert not (va < ZFP_CAVE_HI and ZFP_CAVE_LO < va + ln), f"span straddles cave boundary: {va:#x}+{ln}"
    assert 0x40200000 <= va and va + ln <= ZFP_XIP_MIN, f"DDR span out of bounds: {va:#x}+{ln}"
    return ZFP_KIND_DDR


def load_p2_owned() -> tuple[dict[int, tuple[int, str]], int]:
    owned: dict[int, tuple[int, str]] = {
        0x40338EE8: (0x40338EEC, "zfbridge-entry"),
        0x403E42B4: (0x403E42B8, "zfbridge-entry"),
        0x40338A1C: (0x40338A20, "zfbridge-entry"),
        0x40338AEC: (0x40338AF0, "zfbridge-entry"),
    }
    p2_xip = 0
    for nm in ("zfbridge", "zfm_ctl", "zfm_af", "zfm_sht", "zfm_snd"):
        raw = (P2_DIR / f"{nm}.zfp").read_bytes()
        magic, ver, rcnt, _c, xip, _d, _l, _rb, _sha = struct.unpack_from("<4sIIIIIII32s", raw, 0)
        assert magic == b"ZFP1" and ver == 1
        p2_xip += xip
        pos = 64
        for _ in range(rcnt):
            va, ln, _kind = struct.unpack_from("<QII", raw, pos)
            pos += 80 + ln
            owned[va] = (va + ln, nm)
    return owned, p2_xip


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
    stock_eg = STOCK_EG_PATH.read_bytes()
    assert len(stock_eg) == 79144343

    global_owned, p2_xip = load_p2_owned()
    protected = {0x40338EE8, 0x403E42B4, 0x40D65E7C}
    h_txt = ZFLUT_PATCH_H.read_text(encoding="utf-8")
    zflut_all = set(
        int(x, 16) for x in re.findall(r"UINT64_C\((0x[0-9a-fA-F]+)\)", h_txt)
        if 0x40000000 <= int(x, 16) < 0x45000000
    )
    str_clamps = {0x40338F6C, 0x40339034, 0x40339070, 0x40339134, 0x40339228, 0x40339280, 0x40339324, 0x403393E8}
    zflut_unique = zflut_all - str_clamps
    assert len(zflut_unique) == 28

    stats = {"low_moved": 0, "in_code_ptrs": 0, "tbl_ptrs": 0, "out_brs": 0,
             "hi_brs": 0, "hi_ptrs": 0, "movk_fixed": 0}
    raw_spans: list[tuple[int, bytes, bytes]] = []
    for fid in P3_FEATURES:
        sp = decode_feature_spans(stock_eg, fid)
        if fid == "16-image-area":
            sp = exclude_range(sp, 0x40961590, 0x409615C0)
        if fid == "46-vertical-video":
            cb_off = zflib.off(0xA028EC750)
            cb_orig = stock_eg[cb_off:cb_off + 8]
            assert cb_orig == struct.pack("<Q", 0x4057CB6C), f"unexpected 0xa028ec750 orig: {cb_orig.hex()}"
            sp.append((0xA028EC750, cb_orig, struct.pack("<Q", 0x409990EC)))
        for va, orig, new in sp:
            raw_spans.append(relocate_span(stock_eg, fid, va, orig, new, stats))

    print(f"[p3] relocation stats: {stats}")
    assert stats["low_moved"] == 35, f"expected 35 relocated spans, got {stats['low_moved']}"
    assert stats["movk_fixed"] == 1, f"expected 1 movk fix (0x410e5808), got {stats['movk_fixed']}"
    assert stats["hi_ptrs"] >= 13, f"expected >=13 shifted high ptrs, got {stats['hi_ptrs']}"

    # Split LIVE_DATA into minimal changed-only diff runs
    spans = split_minimal_live(raw_spans)

    # Strict post-relocation static verification
    leftover_refs = []
    classified: list[tuple[int, int, bytes, bytes]] = []
    for va, orig, new in spans:
        ln = len(new)
        assert va >= 0x40200000, f"unrelocated <0x40200000 span: {va:#x}+{ln}"
        kind = classify_va(va, ln)
        if kind != ZFP_KIND_LIVE:
            for pva in protected:
                assert not (va <= pva < va + ln), f"zfm_vid hits protected site {pva:#x}"
            for lva in zflut_unique:
                assert not (va < lva + 4 and lva < va + ln), f"zfm_vid hits zflut site {lva:#x}"
            for i in range(0, ln - 3, 4):
                wd = struct.unpack_from("<I", new, i)[0]
                if (wd & 0x7FE00000) == 0x72A00000 and ((wd >> 5) & 0xFFFF) in (0x4019, 0x401E):
                    leftover_refs.append(("movk", hex(va + i), hex(wd)))
                if (wd & 0x7C000000) == 0x14000000:
                    imm = (wd & 0x03FFFFFF) - (1 << 26) if (wd & (1 << 25)) else (wd & 0x03FFFFFF)
                    tgt = va + i + imm * 4
                    if zone_delta_for(tgt) is not None:
                        leftover_refs.append(("br", hex(va + i), hex(tgt)))
        for i in range(0, ln - 7, 4):
            q = struct.unpack_from("<Q", new, i)[0]
            if zone_delta_for(q) is not None:
                leftover_refs.append(("qptr", hex(va + i), hex(q)))
        for other_va, (other_end, other_name) in global_owned.items():
            if va < other_end and other_va < va + ln:
                raise AssertionError(f"OVERLAP: zfm_vid {va:#x}+{ln} vs {other_name} {other_va:#x}..{other_end:#x}")
        global_owned[va] = (va + ln, "zfm_vid")
        classified.append((kind, va, orig, new))

    # Also verify zfbridge.zfp has zero leftover refs into RELOC_ZONES
    br_raw = (P2_DIR / "zfbridge.zfp").read_bytes()
    _, _, br_cnt = struct.unpack_from("<4sII", br_raw, 0)
    pos = 64
    for _ in range(br_cnt):
        va, ln, kind = struct.unpack_from("<QII", br_raw, pos)
        data = br_raw[pos + 80:pos + 80 + ln]
        pos += 80 + ln
        for i in range(0, ln - 3, 4):
            wd = struct.unpack_from("<I", data, i)[0]
            if zone_delta_for(wd) is not None:
                leftover_refs.append(("zfbridge_ptr", hex(va + i), hex(wd)))
    assert not leftover_refs, f"LEFTOVER REFS INTO OLD <0x40200000 ZONES: {leftover_refs[:20]}"
    print("[p3] post-relocation audit: 0 leftover refs in zfm_vid & zfbridge, 0 overlaps!")

    classified.sort(key=lambda t: (t[0], t[1]))
    counts = {ZFP_KIND_CAVE: 0, ZFP_KIND_XIP: 0, ZFP_KIND_DDR: 0, ZFP_KIND_LIVE: 0}
    rb_bytes = 0
    body = bytearray()
    for kind, va, orig, new in classified:
        counts[kind] += 1
        if kind in (ZFP_KIND_DDR, ZFP_KIND_LIVE):
            rb_bytes += len(new)
        body += struct.pack("<QII32s32s", va, len(new), kind, sha256(orig), sha256(new))
        body += new

    hdr = struct.pack(
        "<4sIIIIIII32s",
        b"ZFP1", 1, len(classified),
        counts[ZFP_KIND_CAVE], counts[ZFP_KIND_XIP], counts[ZFP_KIND_DDR], counts[ZFP_KIND_LIVE],
        rb_bytes, ZF_C301_SHA,
    )
    blob = hdr + bytes(body)
    digest = sha256(blob)
    zfp_path = OUT_ROOT / "zfm_vid.zfp"
    zfp_path.write_bytes(blob)

    rb_slots = counts[ZFP_KIND_DDR] + counts[ZFP_KIND_LIVE]
    PIN_DIR.mkdir(parents=True, exist_ok=True)
    sha_csv = ", ".join(f"0x{b:02x}" for b in digest)
    (PIN_DIR / "zfp_pin_zfm_vid.h").write_text(
        f"/* Auto-generated by fenestra-zf-suite/tools/gen_phase3_pack.py */\n"
        f"#ifndef ZFP_PIN_ZFM_VID_H\n"
        f"#define ZFP_PIN_ZFM_VID_H\n"
        f"#include <stdint.h>\n"
        f"#define ZFP_FILENAME   \"zfm_vid.zfp\"\n"
        f"#define ZFP_FILE_BYTES {len(blob)}u\n"
        f"static const uint8_t k_zfp_sha256[32] = {{ {sha_csv} }};\n"
        f"#endif\n",
        encoding="ascii",
    )
    print(
        f"[zfp] zfm_vid .zfp: {len(blob):6d} B | n={len(classified)} "
        f"C={counts[ZFP_KIND_CAVE]} X={counts[ZFP_KIND_XIP]} D={counts[ZFP_KIND_DDR]} L={counts[ZFP_KIND_LIVE]} "
        f"| rb={rb_slots} slots/{rb_bytes}B sha256={digest.hex()[:16]}"
    )
    print(f"[sum] P2+P3 TOTAL XIP spans={p2_xip + counts[ZFP_KIND_XIP]} (P2={p2_xip}, P3={counts[ZFP_KIND_XIP]})")
    assert counts[ZFP_KIND_XIP] <= 200, f"P3 XIP too high: {counts[ZFP_KIND_XIP]}"
    assert rb_slots <= 3072, f"P3 rb_slots overflow: {rb_slots}"
    assert rb_bytes <= 12288, f"P3 rb_bytes overflow: {rb_bytes}"

    build_wlm("zfm_vid", PACK_MOD / "src" / "zfm_vid.c", [PACK_MOD / "src", COMMON_MOD / "include", PIN_DIR])
    print("PHASE3_PACK_BUILT_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
