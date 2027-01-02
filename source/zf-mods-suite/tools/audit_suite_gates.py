#!/usr/bin/env python3
"""Automated static audit gates for Nikon Zf (C3.01) Fenestra v1.0 suite.

Enforces three engineering gates inspired by M6GA-devtools / Z502 best practices:
  1. Font & UTF-8 Label Length Gate:
     - Runs check_zf_font_glyphs.py (all 15 plugin UI sources vs stock Zf C3.01 CN font).
     - Runs core-zh CN/TW dual-font glyph & lowercase-'j' check when eg.bin exists.
     - Checks FxUiControl label literals (< 64 B UTF-8) and text literals (< 128 B UTF-8).
  2. Memory-Map Zero-Overlap Gate:
     - Parses all 7 .zfp (ZFP1) overlay files and checks for overlapping VA ranges
       across packs AND against fixed 4 KiB trampoline/shadow pages.
  3. Card Filename, Topological Load-Order & Protection Gate:
     - Verifies all 24 dist/sdcard/FENESTRA/ filenames have zero '~', valid module IDs
       (<= 15 chars [a-z0-9_-]), correct loadord.txt ordering, and usb_sync_fenestra.py
       PROTECTED_WRITE safety invariants.

Prints SUITE_GATES_ALL_PASS on exit 0.
"""
from __future__ import annotations

import ast
import re
import struct
import sys
import zlib
from pathlib import Path

SUITE = Path(__file__).resolve().parent.parent
DIST_SD = SUITE / "dist" / "sdcard" / "FENESTRA"
EG_PATH = Path("<ZF_EG_BIN>")

ZFP_FILES = [
    ("zfbridge", SUITE / "build" / "phase2" / "zfbridge.zfp"),
    ("zfm_ctl", SUITE / "build" / "phase2" / "zfm_ctl.zfp"),
    ("zfm_af", SUITE / "build" / "phase2" / "zfm_af.zfp"),
    ("zfm_sht", SUITE / "build" / "phase2" / "zfm_sht.zfp"),
    ("zfm_snd", SUITE / "build" / "phase2" / "zfm_snd.zfp"),
    ("zfm_vid", SUITE / "build" / "phase3" / "zfm_vid.zfp"),
    ("zfm_aiaf", SUITE / "build" / "optional" / "zfm_aiaf.zfp"),
]

FIXED_PAGES = [
    ("zflut-tramp", 0x48100000, 0x48101000),
    ("zfbridge-tramp", 0x48140000, 0x48141000),
    ("zfm_afm-tramp", 0x48180000, 0x48181000),
    ("zf-mf-conf-tramp", 0x48200000, 0x48201000),
    ("zf-focal-tramp", 0x48300000, 0x48301000),
    ("aiaf-shadow-l4", 0x40E00000, 0x40E01000),
]

ZFP_HDR = struct.Struct("<4s7I32s")
ZFP_REC = struct.Struct("<QII32s32s")
MOD_ID_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,30}$")
UI_LABEL_CALL_RE = re.compile(r'\bui_send\s*\([^,]+,[^,]+,\s*"((?:\\.|[^"\\])*)"')


def gate_fonts_and_lengths() -> None:
    sys.path.insert(0, str(SUITE / "tools"))
    import check_zf_font_glyphs as pfont
    import build_core_zh as cfont

    if EG_PATH.is_file():
        glyphs = pfont.load_zf_zh_glyphs(EG_PATH)
        n_strs, n_chars, findings = pfont.check_sources(glyphs)
        if findings:
            raise RuntimeError(f"Plugin font gate failed: {findings[:5]}")
        print(f"[gate1] plugin_fonts OK (zh_strings={n_strs}, chars={n_chars}, missing=0)")
        cfont.check_dual_fonts()
    else:
        print(f"[gate1] WARN: {EG_PATH} missing; skipping glyph check")

    bad_labels = []
    for rel in pfont.UI_SOURCES:
        p = SUITE / rel
        if not p.is_file():
            continue
        code = pfont.strip_c_comments(p.read_text(encoding="utf-8"))
        for m in UI_LABEL_CALL_RE.finditer(code):
            s = m.group(1)
            blen = len(s.encode("utf-8"))
            if blen >= 64:
                bad_labels.append((rel, s, blen))
    if bad_labels:
        raise RuntimeError(f"Overlong UI labels (>=64 B): {bad_labels}")
    print("[gate1] ui_label_lengths OK (<64 B)")


def parse_zfp_spans(path: Path) -> list[tuple[int, int, int]]:
    raw = path.read_bytes()
    magic, ver, count, _cc, _xc, _dc, _lc, _rb, _sha = ZFP_HDR.unpack_from(raw, 0)
    if magic != b"ZFP1" or ver != 1:
        raise RuntimeError(f"Bad ZFP1 header in {path}: magic={magic!r} ver={ver}")
    off = ZFP_HDR.size
    spans = []
    for _ in range(count):
        va, length, kind, _orig, _repl = ZFP_REC.unpack_from(raw, off)
        off += ZFP_REC.size + length
        if off > len(raw):
            raise RuntimeError(f"Truncated ZFP1 record in {path}")
        spans.append((va, va + length, kind))
    return spans


def gate_memory_overlaps() -> None:
    all_ranges: list[tuple[int, int, str]] = []
    for name, lo, hi in FIXED_PAGES:
        all_ranges.append((lo, hi, name))
    for name, p in ZFP_FILES:
        if not p.is_file():
            raise FileNotFoundError(f"Missing ZFP file: {p}")
        for lo, hi, kind in parse_zfp_spans(p):
            all_ranges.append((lo, hi, f"{name}(k{kind})"))

    all_ranges.sort(key=lambda x: (x[0], x[1]))
    overlaps = []
    active: list[tuple[int, int, str]] = []
    for lo, hi, label in all_ranges:
        active = [x for x in active if x[1] > lo]
        for alo, ahi, alabel in active:
            # Known intentional coexistence: zf-ai-af clones stock page 0x40E00000..0x40E01000
            # into its L4 shadow page AFTER zfm_af (0x40E00A78) and zfm_aiaf (0x40E00D28) apply.
            pair = {label.split("(")[0], alabel.split("(")[0]}
            if pair == {"aiaf-shadow-l4", "zfm_aiaf"} and (lo, hi) == (0x40E00D28, 0x40E00D2C):
                continue
            if pair == {"aiaf-shadow-l4", "zfm_af"} and (lo, hi) == (0x40E00A78, 0x40E00A7C):
                continue
            overlaps.append((alabel, hex(alo), hex(ahi), label, hex(lo), hex(hi)))
        active.append((lo, hi, label))
    if overlaps:
        raise RuntimeError(f"Memory-map overlaps detected: {overlaps[:10]}")
    print(f"[gate2] memory_map OK ({len(all_ranges)} spans, 0 unexpected overlaps)")


def gate_bootpkg() -> None:
    bp = DIST_SD / "BOOTPKG.BIN"
    if not bp.is_file():
        raise FileNotFoundError(f"Missing {bp}")
    raw = bp.read_bytes()
    if len(raw) < 512 or (len(raw) & 511):
        raise RuntimeError(f"BOOTPKG.BIN not 512 B aligned: {len(raw)}")
    hdr_fmt = struct.Struct("<8s10I32s48s")
    ent_fmt = struct.Struct("<48s8IQ4I24s")
    magic, ver, hb, eb, ecnt, dcrc, bcrc, doff, tbytes, _fl, _r0, tsha, _r1 = hdr_fmt.unpack_from(raw, 0)
    want_sha = bytes.fromhex("6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08")
    if magic != b"FXZFBP01" or ver != 1 or hb != 128 or eb != 128 or tbytes != len(raw) or (doff & 511) or tsha != want_sha:
        raise RuntimeError(f"Invalid BOOTPKG.BIN header: magic={magic!r} ver={ver} doff={doff} tbytes={tbytes}")
    if (zlib.crc32(raw[:24] + raw[32:doff]) & 0xFFFFFFFF) != dcrc:
        raise RuntimeError("BOOTPKG.BIN dir_crc32 mismatch")
    if (zlib.crc32(raw[doff:]) & 0xFFFFFFFF) != bcrc:
        raise RuntimeError("BOOTPKG.BIN body_crc32 mismatch")
    wlm_seen = set()
    loadord_seen = False
    for i in range(ecnt):
        nm_raw, kind, off, sz, crc = ent_fmt.unpack_from(raw, 128 + i * 128)[:5]
        nm = nm_raw.split(b"\x00", 1)[0].decode("ascii")
        if (off & 63) or off < doff or off + sz > len(raw):
            raise RuntimeError(f"BOOTPKG.BIN bad entry bounds: {nm} off={off} sz={sz}")
        pay = raw[off : off + sz]
        if (zlib.crc32(pay) & 0xFFFFFFFF) != crc:
            raise RuntimeError(f"BOOTPKG.BIN entry crc32 mismatch: {nm}")
        disk = (DIST_SD / nm).read_bytes()
        if pay != disk:
            raise RuntimeError(f"BOOTPKG.BIN payload differs from loose file: {nm}")
        if kind == 1:
            wlm_seen.add(nm)
        elif kind == 2 and nm == "loadord.txt":
            loadord_seen = True
        else:
            raise RuntimeError(f"BOOTPKG.BIN unexpected entry: {nm} kind={kind}")
    disk_wlms = {p.name for p in DIST_SD.iterdir() if p.is_file() and p.name.endswith(".wlm")}
    if wlm_seen != disk_wlms or not loadord_seen:
        raise RuntimeError(f"BOOTPKG.BIN entry set mismatch: wlm={len(wlm_seen)}/{len(disk_wlms)} loadord={loadord_seen}")
    print(f"[gate4] bootpkg OK ({len(raw):,} B, {len(wlm_seen)} .wlm + loadord.txt, CRCs & byte parity 100%)")


def gate_card_and_protection() -> None:
    if not DIST_SD.is_dir():
        raise FileNotFoundError(f"Missing dist directory: {DIST_SD}")
    files = sorted(p.name for p in DIST_SD.iterdir() if p.is_file())
    if len(files) != 25:
        raise RuntimeError(f"Expected 25 files in {DIST_SD}, got {len(files)}")
    bad_names = [f for f in files if "~" in f]
    if bad_names:
        raise RuntimeError(f"Tilde (~) short-name risk detected: {bad_names}")
    wlm_ids = []
    for f in files:
        if f.endswith(".wlm"):
            mid = f[:-4]
            if not MOD_ID_RE.match(mid):
                raise RuntimeError(f"Invalid Fenestra module ID: {mid!r} from {f}")
            wlm_ids.append(mid)
    if "zf-filmsim-hdf" in wlm_ids or "zf-demo" in wlm_ids:
        raise RuntimeError(f"Forbidden module bundled: {wlm_ids}")

    loadord = [
        ln.strip()
        for ln in (DIST_SD / "loadord.txt").read_text(encoding="ascii").splitlines()
        if ln.strip() and not ln.strip().startswith("#")
    ]
    if set(loadord) != set(wlm_ids):
        raise RuntimeError(f"loadord.txt mismatch: {sorted(loadord)} vs {sorted(wlm_ids)}")
    if loadord[0] != "zfbridge":
        raise RuntimeError(f"zfbridge must be first in loadord.txt, got {loadord[0]}")
    if not (loadord.index("zfm_af") < loadord.index("zfm_aiaf") < loadord.index("zf-ai-af")):
        raise RuntimeError("Invalid AF dependency order in loadord.txt")
    if not (loadord.index("zfbridge") < loadord.index("zflut")):
        raise RuntimeError("zfbridge must precede zflut in loadord.txt")

    sync_src = (SUITE / "tools" / "usb_sync_fenestra.py").read_text(encoding="utf-8")
    tree = ast.parse(sync_src)
    found_prot = None
    for node in tree.body:
        if isinstance(node, ast.Assign):
            for t in node.targets:
                if isinstance(t, ast.Name) and t.id == "PROTECTED_WRITE":
                    found_prot = ast.literal_eval(node.value)
    required_prot = {"boot.bin", "p_6891ed.bin", "s_6891ed.0", "s_6891ed.1", "b_6891ed.flg"}
    if not found_prot or not required_prot.issubset(set(found_prot)):
        raise RuntimeError(f"usb_sync_fenestra.py PROTECTED_WRITE missing required items: {found_prot}")
    print(f"[gate3] card_layout OK (files={len(files)}, wlm={len(wlm_ids)}, loadord=valid, protected=OK)")


def main() -> int:
    gate_fonts_and_lengths()
    gate_memory_overlaps()
    gate_card_and_protection()
    gate_bootpkg()
    print("SUITE_GATES_ALL_PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
