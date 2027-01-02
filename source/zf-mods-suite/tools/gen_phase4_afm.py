#!/usr/bin/env python3
"""Generate & statically verify Phase 4 Fenestra zero-heap AF model loader:
  zfm_afm.wlm + zfm_afm.bin (AFM1 v1 container for 33-afmodels: 7 slots, 39 records).

Zero Pool 0 ('General') heap payload allocation & zero XIP shadow pages.
Hooks 3 Stage-4 DDR `bl` sites via 4 KiB RWX trampoline at 0x48180000:
  - 0x40c932f4 (XM6 DSP loader: DSP_0 / DSP_1)
  - 0x40c9be20 (IPU PCNNP bulk loader)
  - 0x40c9c170 (IPU PCNNP single-slot loader)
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
import zlib
from pathlib import Path

SUITE = Path("<workspace>/fenestra-zf-suite")
OUT_ROOT = SUITE / "build" / "phase4"
PIN_DIR = OUT_ROOT / "pins"
P2_DIR = SUITE / "build" / "phase2"
P3_DIR = SUITE / "build" / "phase3"
AFM_MOD = SUITE / "modules" / "zf-mods-afm"
COMMON_MOD = SUITE / "modules" / "zf-mods-common"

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

sys.path.insert(0, str(SUITE / "tools"))
import gen_phase2_packs as g2
import gen_phase3_pack as g3

TRAMP_VA = 0x48180000
ZF_C301_SHA = bytes.fromhex("6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08")

# 7 permanent DRAM model slots (verified via disassembly + live QEMU probe)
# (name, rom_base, rom_len, slot_kind, slot_index, dram_va_in_stock_qemu)
SLOTS = [
    ("DSP_0",     0x41D4BD80, 0x0FE9B0, 0, 4, 0xA02470000),
    ("DSP_1",     0x41E4A730, 0x108770, 1, 5, 0xA025F0000),
    ("PCNNP_700", 0x42070000, 0x140000, 2, 0, 0xA00CEC000),
    ("PCNNP_740", 0x42260000, 0x120000, 2, 3, 0xA00EAC000),
    ("PCNNP_744", 0x42380000, 0x180000, 2, 8, 0xA0124C000),
    ("PCNNP_750", 0x42500000, 0x120000, 2, 4, 0xA00FCC000),
    ("PCNNP_754", 0x42620000, 0x180000, 2, 9, 0xA013CC000),
]

HOOK_SITES = [
    ("dsp_copy",      0x40C932F4, 0x940062E4, "afm_tramp_dsp"),
    ("ipu_copy_bulk", 0x40C9BE20, 0x94004142, "afm_tramp_ipu"),
    ("ipu_copy_one",  0x40C9C170, 0x9400406E, "afm_tramp_ipu"),
]


def sha256(b: bytes) -> bytes:
    return hashlib.sha256(b).digest()


def enc_bl(src: int, dst: int) -> int:
    diff = dst - src
    assert diff % 4 == 0 and -(1 << 27) <= diff < (1 << 27), f"bl out of range: {src:#x}->{dst:#x}"
    return 0x94000000 | ((diff >> 2) & 0x03FFFFFF)


def compile_tramp() -> tuple[bytes, dict[str, int]]:
    tramp_s = AFM_MOD / "src" / "afm_tramp.S"
    with tempfile.TemporaryDirectory(prefix="afm_tramp_") as td:
        obj = Path(td) / "t.o"
        elf = Path(td) / "t.elf"
        raw = Path(td) / "t.bin"
        subprocess.run(["clang", "--target=aarch64-none-elf", "-c", str(tramp_s), "-o", str(obj)], check=True)
        subprocess.run(["ld.lld", "-m", "aarch64elf", "-Ttext", hex(TRAMP_VA), str(obj), "-o", str(elf)], check=True)
        subprocess.run(["llvm-objcopy", "-O", "binary", str(elf), str(raw)], check=True)
        nm_out = subprocess.check_output(["llvm-nm", "--defined-only", str(elf)], text=True)
        syms: dict[str, int] = {}
        for line in nm_out.splitlines():
            parts = line.split()
            if len(parts) == 3:
                syms[parts[2]] = int(parts[0], 16)
        data = raw.read_bytes()
    assert len(data) <= 256, f"afm_tramp too large: {len(data)}"
    assert syms.get("afm_tramp_dsp") == TRAMP_VA, syms
    assert syms.get("afm_tramp_ipu") == TRAMP_VA + 0x10, syms
    print(f"[p4] afm_tramp.bin={len(data)} B syms={ {k: hex(v) for k, v in syms.items()} }")
    return data, syms


def check_hook_conflicts(stock_eg: bytes) -> None:
    owned, _ = g3.load_p2_owned()
    # Add zfm_vid owned spans
    raw = (P3_DIR / "zfm_vid.zfp").read_bytes()
    _, _, rcnt = struct.unpack_from("<4sII", raw, 0)
    pos = 64
    for _ in range(rcnt):
        va, ln, _ = struct.unpack_from("<QII", raw, pos)
        pos += 80 + ln
        owned[va] = (va + ln, "zfm_vid")
    # Add zflut unique sites
    h_txt = ZFLUT_PATCH_H.read_text(encoding="utf-8")
    for x in re.findall(r"UINT64_C\((0x[0-9a-fA-F]+)\)", h_txt):
        va = int(x, 16)
        if 0x40000000 <= va < 0x45000000:
            owned[va] = (va + 4, "zflut")
    for pva in (0x40338EE8, 0x403E42B4, 0x40D65E7C):
        owned[pva] = (pva + 4, "fenestra-core")

    for label, va, exp_word, _ in HOOK_SITES:
        got = struct.unpack_from("<I", stock_eg, va - 0x40160000)[0]
        assert got == exp_word, f"{label} @{va:#x}: stock word {got:#x} != {exp_word:#x}"
        assert g2.classify_va(va, 4) == 3, f"{label} @{va:#x}: not DDR!"
        hits = [nm for ova, (oend, nm) in owned.items() if ova < va + 4 and va < oend]
        assert not hits, f"{label} @{va:#x} overlaps {hits}"
    print("[p4] hook audit: 3/3 exact stock DDR `bl` words, 0 conflicts!")


def slice_digest_obj(data: bytes) -> dict[str, object]:
    n = len(data)
    win = min(256, n)
    mid = max(0, (n - win) // 2)
    tail = max(0, n - win)
    return {
        "len": n,
        "win": win,
        "head_off": 0, "head_sha": sha256(data[:win]).hex(),
        "mid_off": mid, "mid_sha": sha256(data[mid:mid+win]).hex(),
        "tail_off": tail, "tail_sha": sha256(data[tail:tail+win]).hex(),
    }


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
    stock_eg = STOCK_EG_PATH.read_bytes()
    assert len(stock_eg) == 79144343

    tramp_bytes, syms = compile_tramp()
    check_hook_conflicts(stock_eg)

    spans = g2.decode_feature_spans(stock_eg, "33-afmodels")
    assert len(spans) == 39, f"expected 39 records, got {len(spans)}"

    slot_recs: list[list[tuple[int, int, bytes, bytes]]] = [[] for _ in SLOTS]
    for va, orig, new in spans:
        end = va + len(new)
        matched = [
            idx for idx, (_nm, rb, rl, _k, _si, _dva) in enumerate(SLOTS)
            if rb <= va and end <= rb + rl
        ]
        assert len(matched) == 1, f"record {va:#x}..{end:#x} matched {matched}"
        sidx = matched[0]
        slot_recs[sidx].append((va - SLOTS[sidx][1], va, orig, new))

    # Sort ascending within each slot and check non-overlap
    for sidx, lst in enumerate(slot_recs):
        lst.sort(key=lambda t: t[0])
        prev_end = 0
        for rel, _va, _orig, new in lst:
            assert rel >= prev_end, f"overlap in {SLOTS[sidx][0]}: {rel:#x} < {prev_end:#x}"
            prev_end = rel + len(new)
        print(f"[p4] slot[{sidx}] {SLOTS[sidx][0]:9s}: {len(lst):2d} recs, {sum(len(t[3]) for t in lst):7d} B")

    meta_hdr_bytes = 64
    meta_slots_bytes = len(SLOTS) * 64
    meta_recs_bytes = len(spans) * 80
    meta_rcrc_bytes = len(spans) * 4
    meta_raw_bytes = meta_hdr_bytes + meta_slots_bytes + meta_recs_bytes + meta_rcrc_bytes
    assert meta_raw_bytes == 3788, meta_raw_bytes
    meta_total = 4096  # 8 x 512 B sectors

    def pad_to_512(buf: bytearray) -> None:
        rem = len(buf) & 511
        if rem:
            buf += b"\x00" * (512 - rem)

    slot_descs = bytearray()
    rec_descs = bytearray()
    repl_crcs: list[int] = []
    payload = bytearray()
    verify_recs = []

    rec_cursor = 0
    for sidx, (nm, rb, rl, kind, slot_index, dram_va) in enumerate(SLOTS):
        lst = slot_recs[sidx]
        first_rec = rec_cursor
        s_sha = sha256(stock_eg[rb - 0x40160000 : rb - 0x40160000 + rl])
        slot_descs += struct.pack("<QIIIIII32s", rb, rl, kind, slot_index, first_rec, len(lst), 0, s_sha)
        # Align the first record of every slot to a 512 B sector boundary
        pad_to_512(payload)
        for rel, va, orig, new in lst:
            file_off = meta_total + len(payload)
            payload += new
            o_sha = sha256(orig)
            r_sha = sha256(new)
            o_crc = zlib.crc32(orig) & 0xFFFFFFFF
            r_crc = zlib.crc32(new) & 0xFFFFFFFF
            repl_crcs.append(r_crc)
            rec_descs += struct.pack("<IIII32s32s", rel, len(new), file_off, o_crc, o_sha, r_sha)
            verify_recs.append({
                "slot": nm,
                "slot_idx": sidx,
                "slot_kind": kind,
                "slot_index": slot_index,
                "rom_va": hex(va),
                "slot_offset": rel,
                "file_off": file_off,
                "bytes": len(new),
                "orig_crc32": f"0x{o_crc:08x}",
                "repl_crc32": f"0x{r_crc:08x}",
                "differs_from_stock": orig != new,
                "repl": slice_digest_obj(new),
                "orig": slice_digest_obj(orig),
            })
            rec_cursor += 1

    assert rec_cursor == 39
    pad_to_512(payload)
    file_bytes = meta_total + len(payload)
    assert (file_bytes & 511) == 0, file_bytes
    hdr = struct.pack(
        "<4sIIIIIII32s",
        b"AFM2", 2, len(SLOTS), rec_cursor, file_bytes, meta_total, 0, 0, ZF_C301_SHA,
    )
    rcrc_bytes = struct.pack(f"<{rec_cursor}I", *repl_crcs)
    meta_pad = b"\x00" * (meta_total - meta_raw_bytes)
    meta = bytes(hdr) + bytes(slot_descs) + bytes(rec_descs) + rcrc_bytes + meta_pad
    assert len(meta) == meta_total
    meta_sha = sha256(meta)
    full_blob = meta + bytes(payload)
    full_sha = sha256(full_blob)

    afm_bin = OUT_ROOT / "zfm_afm.bin"
    afm_bin.write_bytes(full_blob)
    print(f"[p4] zfm_afm.bin (AFM2): {len(full_blob)} B (meta={meta_total} B, payload={len(payload)} B) sha256={full_sha.hex()[:16]}")

    verify_json = OUT_ROOT / "zfm_afm_verify.json"
    verify_json.write_text(
        json.dumps(
            {
                "slots": [
                    {"name": nm, "rom_base": hex(rb), "rom_len": rl, "kind": kind, "index": si, "dram_va": hex(dva)}
                    for nm, rb, rl, kind, si, dva in SLOTS
                ],
                "records": verify_recs,
                "file_bytes": file_bytes,
                "meta_sha256": meta_sha.hex(),
                "file_sha256": full_sha.hex(),
            },
            indent=2,
        ),
        encoding="utf-8",
    )

    lines = [
        "/* Auto-generated by fenestra-zf-suite/tools/gen_phase4_afm.py */",
        "#ifndef ZFM_AFM_PIN_H",
        "#define ZFM_AFM_PIN_H",
        "#include <stdint.h>",
        f"#define AFM_TRAMP_VA    UINT64_C({TRAMP_VA:#x})",
        f"#define AFM_TRAMP_BYTES {len(tramp_bytes)}u",
        f"#define AFM_HOOK_COUNT  {len(HOOK_SITES)}u",
        '#define AFM_FILENAME    "zfm_afm.bin"',
        f"#define AFM_FILE_BYTES  {file_bytes}u",
        "typedef struct { uint64_t va; uint32_t repl_word; uint8_t orig_sha256[32]; } AfmHookSpec;",
        "static const uint8_t k_afm_tramp_bin[AFM_TRAMP_BYTES] = {",
    ]
    for i in range(0, len(tramp_bytes), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in tramp_bytes[i:i+16]) + ",")
    lines.append("};")
    lines.append("static const AfmHookSpec k_afm_hooks[AFM_HOOK_COUNT] = {")
    for label, va, exp_word, sym_name in HOOK_SITES:
        rw = enc_bl(va, syms[sym_name])
        orig = stock_eg[va - 0x40160000 : va - 0x40160000 + 4]
        assert struct.unpack("<I", orig)[0] == exp_word
        os_ = ", ".join(f"0x{b:02x}" for b in sha256(orig))
        lines.append(f"    /* {label}: {va:#x} -> bl {syms[sym_name]:#x} ({sym_name}) */")
        lines.append(f"    {{ UINT64_C({va:#x}), {rw:#010x}u, {{ {os_} }} }},")
    lines.append("};")
    lines.append(f"static const uint8_t k_afm_meta_sha256[32] = {{ {', '.join(f'0x{b:02x}' for b in meta_sha)} }};")
    lines.append(f"static const uint8_t k_afm_file_sha256[32] = {{ {', '.join(f'0x{b:02x}' for b in full_sha)} }};")
    lines.append("#endif")
    (PIN_DIR / "zfm_afm_pin.h").write_text("\n".join(lines) + "\n", encoding="ascii")

    build_wlm("zfm_afm", AFM_MOD / "src" / "zfm_afm_entry.c", [AFM_MOD / "src", COMMON_MOD / "include", PIN_DIR])
    print("PHASE4_AFM_BUILT_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
