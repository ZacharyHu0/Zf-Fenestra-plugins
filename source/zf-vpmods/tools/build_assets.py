#!/usr/bin/env python3
"""Build Fenestra v1.0 FNOR overlays + shadow page table for zf-mods Video+Photo (mask03).

Sources: zf-mods ZFMLIB02 embedded library (banks base-essentials/photo-shooting/video-log + glue/mask_03),
stock Zf C3.01 EG (79,144,341 B), Fenestra v1.0 host/nor_file.py.

Outputs (in --output):
  zfvpmods-shared.nor  zfvpmods-video.nor  zfvpmods-photo.nor
  shadow_pages.h
  build_receipt.json
"""
from __future__ import annotations
import argparse, json, hashlib, struct, sys, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CODE_BASE = 0x40160000
DATA_DELTA = 0x9FE091000
NOR_BASE_OFF = 0x160000          # EG image starts at NOR offset 0x160000 (zplugin base)
W2_SITE_VA = 0x41147D80
W2_STOCK_END = 0x408D3EF0
W2_TARGET_MASK03 = 0x409F9FB0
HOOK_MENU_PAGE_VA = 0x403E42B4
HOOK_MENU_TEXT_VA = 0x40338EE8
MENU_PAGE_TARGET = 0x40942E00
MENU_TEXT_LOCALIZATION_HANDLER = 0x40918800
MENU_PAGE_VENEER = 0x401A0288
MENU_TEXT_VENEER = 0x401A0240
SHADOW_PAGES = [0x4018E000, 0x4018F000, 0x40190000, 0x40198000, 0x40199000, 0x4019A000,
                0x4019B000, 0x401E8000, 0x401E9000, 0x401EE000, 0x401EF000]
# Pages whose stock mapping contains a Fenestra-v1.0 protected route/range: an XIP 4 KiB shadow
# would be rejected by check_protected_and_self(page_round=1), so their few overlay words are
# installed by the native module (which copies the current page after routes/overlays settle).
RISKY_PAGES = {0x40338000, 0x40D6F000}
# Fenestra v1.0 zf-c301 FNOR bind quirk (QEMU 2026-12-31, tmp/v1mig/QEMU_FINDINGS.md §9):
# long spans in a multi-span batch can trip FxResult FX_INTEGRITY during
# verify_manifest_originals / DDR snapshot (reproducible with a 2-entry pairing of
# 0x40918878+0x40962500; full 3838-entry set fails, 256-byte-chunked set binds PASS).
# Every emitted FNOR span (SOLID and LIVE_DATA) is therefore chunked to <= 256 bytes.
MAX_ENTRY_BYTES = 256


def sha256(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def eg_off(va: int) -> int:
    return va - CODE_BASE if va < 0xA0000000 else va - DATA_DELTA


RUNTIME_CAVE_OVERRIDE_FILE = HERE / 'runtime_cave_orig.json'


def load_runtime_cave():
    """Real-HW cave-region runtime original bytes (observed via read-only USB Debug READ).

    On Nikon Zf C3.01 the low-window cave region [0x408D3EF0, 0x40C00000) is DDR-backed
    but NOT copied by W2; real HW reads 0xFF fill with sparse single-bit-cleared bytes,
    while the stock EG file (and the QEMU DDR model) have zeros.  FNOR SOLID entries there
    must declare the runtime bytes as original_sha256.  See tools/runtime_cave_orig.json.
    """
    if not RUNTIME_CAVE_OVERRIDE_FILE.is_file():
        return None
    d = json.loads(RUNTIME_CAVE_OVERRIDE_FILE.read_text(encoding='utf-8'))
    lo = int(d['window_lo'], 16); hi = int(d['window_hi'], 16); base = int(d['base'])
    ov = {int(k, 16): int(v) for k, v in d['bytes'].items()}
    return lo, hi, base, ov


def runtime_cave_orig(cave, va: int, fallback: bytes) -> bytes:
    if cave is None:
        return fallback
    lo, hi, base, ov = cave
    n = len(fallback)
    if not (lo <= va and va + n <= hi):
        return fallback
    return bytes(ov.get(va + i, base) for i in range(n))


def add_span(groups, name, start, payload: bytes, orig: bytes, flags: int) -> None:
    """Append one overlay span, chunked to <= MAX_ENTRY_BYTES contiguous FNOR entries."""
    assert len(payload) == len(orig) and payload
    off = 0
    while off < len(payload):
        step = min(MAX_ENTRY_BYTES, len(payload) - off)
        groups[name].append((start + off, payload[off:off + step], orig[off:off + step], flags))
        off += step


def enc_b(addr: int, target: int) -> bytes:
    delta = target - addr
    assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27), hex(delta)
    w = 0x14000000 | ((delta >> 2) & 0x03FFFFFF)
    return struct.pack('<I', w)


def enc_bl(addr: int, target: int) -> bytes:
    delta = target - addr
    assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27), hex(delta)
    w = 0x94000000 | ((delta >> 2) & 0x03FFFFFF)
    return struct.pack('<I', w)


def enc_w2_endpoint(end: int) -> bytes:
    lo16 = end & 0xFFFF
    hi16 = (end >> 16) & 0xFFFF
    i0 = 0xD2800008 | (lo16 << 5)
    i1 = 0xF2A00008 | (hi16 << 5)
    return struct.pack('<II', i0, i1)


class ZfmContainer:
    def __init__(self, path: Path):
        self.data = path.read_bytes()
        d = self.data
        assert d[:8] == b'ZFMLIB02'
        cur = 8
        hlen = struct.unpack_from('<I', d, cur)[0]; cur += 4
        self.header = json.loads(d[cur:cur + hlen].decode('utf-8')); cur += hlen
        count = struct.unpack_from('<I', d, cur)[0]; cur += 4
        self.entries = {}
        for _ in range(count):
            nl = struct.unpack_from('<H', d, cur)[0]; cur += 2
            name = d[cur:cur + nl].decode('utf-8'); cur += nl
            raw_len = struct.unpack_from('<I', d, cur)[0]; cur += 4
            sha = d[cur:cur + 32]; cur += 32
            clen = struct.unpack_from('<I', d, cur)[0]; cur += 4
            off = cur; cur += clen
            self.entries[name] = (raw_len, sha, off, clen)
        assert cur == len(d), (cur, len(d))

    def json(self, name: str):
        raw_len, sha, off, clen = self.entries[name]
        raw = zlib.decompress(self.data[off:off + clen])
        assert len(raw) == raw_len and hashlib.sha256(raw).digest() == sha, name
        return json.loads(raw.decode('utf-8'))

    def raw(self, name: str) -> bytes:
        raw_len, sha, off, clen = self.entries[name]
        raw = zlib.decompress(self.data[off:off + clen])
        assert len(raw) == raw_len and hashlib.sha256(raw).digest() == sha, name
        return raw


class Rec:
    __slots__ = ('va', 'ln', 'sha16', 'patched', 'source', 'owner', 'action')
    def __init__(self, va, ln, sha16, patched, source):
        self.va = va; self.ln = ln; self.sha16 = sha16; self.patched = bytearray(patched)
        self.source = source; self.owner = None; self.action = None


def load_payload(payload, stock: bytes, source: str):
    recs = []
    for r in payload['records']:
        va = int(r[0], 16); ln = r[1]; sha16 = r[2]
        m = r[3]
        mask = bytearray(bytes.fromhex(m) if isinstance(m, str) else bytes(m))
        assert len(mask) == ln, (source, r[0])
        recs.append([va, ln, sha16, mask])
    for ri, at, src, clen in payload['copies']:
        va, ln, sha16, mask = recs[ri]
        o = eg_off(va)
        a = stock[o + at:o + at + clen]; b = stock[src:src + clen]
        assert len(a) == clen and len(b) == clen, (source, ri, at, src, clen)
        mask[at:at + clen] = bytes(x ^ y for x, y in zip(a, b))
    out = []
    for va, ln, sha16, mask in recs:
        o = eg_off(va)
        assert 0 <= o and o + ln <= len(stock), (source, hex(va), ln)
        assert sha256(stock[o:o + ln])[:16] == sha16, (source, hex(va), sha16, sha256(stock[o:o + ln])[:16])
        out.append(Rec(va, ln, sha16, bytes(x ^ y for x, y in zip(stock[o:o + ln], mask)), source))
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--zf-mods-src', type=Path, default=ROOT / 'tmp/zf-mods-src')
    ap.add_argument('--fenestra-src', type=Path, default=ROOT / 'tmp/zf-c64-slots-work/fenestra-v1')
    ap.add_argument('--stock-eg', type=Path, default=ROOT / 'tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin')
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--w2-end', type=lambda x: int(x, 0), default=None,
                    help='optional W2 endpoint override (not needed: boot W2 copy precedes module bind)')
    ap.add_argument('--no-w2', action='store_true')
    ap.add_argument('--live-data', action='store_true', help='also emit FX_NOR_ENTRY_LIVE_DATA entries for data records')
    ap.add_argument('--drop-feature', action='append', default=None,
                    help='drop base-essentials records owned by this feature (repeatable; default: 00-platform)')
    args = ap.parse_args(argv)

    stock = args.stock_eg.read_bytes()
    stock_sha = sha256(stock)
    assert len(stock) == 79144341 and stock_sha == '6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08', (len(stock), stock_sha)
    zfm = ZfmContainer(args.zf_mods_src / 'app/embedded/zf-mods-library.zfm')
    out_dir = args.output.resolve(); out_dir.mkdir(parents=True, exist_ok=True)

    # ---- feature owner map from all-features records (va,len,sha16) ----
    feats_dir = args.zf_mods_src / 'scripts/library/features'
    owner_map = {}
    for f in sorted(feats_dir.glob('*.json')):
        d = json.loads(f.read_text(encoding='utf-8'))
        for va, ln, sha16, ops in d['records']:
            owner_map.setdefault((int(va, 16), ln, sha16), d['id'])

    base = load_payload(zfm.json('banks/base-essentials.json'), stock, 'shared')
    photo = load_payload(zfm.json('banks/photo-shooting.json'), stock, 'photo')
    video = load_payload(zfm.json('banks/video-log.json'), stock, 'video')
    glue = load_payload(zfm.json('glue/mask_03.json'), stock, 'shared')
    all_recs = base + photo + video + glue

    # ---- classify ----
    # base-essentials features are mutually referenced (30-menus -> 29-focal-length,
    # 29-focal-length -> 22-battery, ...); keep all except 00-platform (Fenestra replaces it).
    # 28-localization's 8 four-byte records are NOT language unlocks: they clamp the stock text
    # attribute getter's count bound to constant 0xBB6 so zf-mods high text ids (>=0x6000, e.g.
    # 0x751B) are treated as id 0 instead of indexing past the font table.  Dropping them crashed
    # the video recording-spec page on QEMU (v23vid: Data abort PC 0x40339008, FAR 0xB100000521).
    DROP_BASE_FEATURES = set(args.drop_feature) if args.drop_feature else {'00-platform'}
    # Shared cave helper: 0x40916000 (9896 B) is owned by 22-battery, but 29-focal-length's kept
    # record 0x408f5000 branches into 0x40916078 (inside this blob). Keep the blob when 22-battery
    # is dropped; the battery-specific hooks/menu/data records are still dropped.
    KEEP_SHARED_RECORDS = {(0x40916000, 9896)}
    for r in base:
        key = (r.va, r.ln, r.sha16)
        r.owner = owner_map.get(key, '?')
        if r.va == HOOK_MENU_PAGE_VA:
            r.action = 'hook_module_page'
        elif r.va == HOOK_MENU_TEXT_VA:
            r.action = 'hook_module_text'
        elif r.owner in DROP_BASE_FEATURES and (r.va, r.ln) not in KEEP_SHARED_RECORDS:
            r.action = 'drop_excluded_feature'
        else:
            r.action = 'overlay'
    for r in video:
        r.owner = owner_map.get((r.va, r.ln, r.sha16), '?')
        if r.va < 0x40200000:
            r.action = 'shadow'
        else:
            r.action = 'overlay'
    for r in photo:
        r.owner = owner_map.get((r.va, r.ln, r.sha16), '?')
        assert r.va >= 0x40200000, hex(r.va)
        r.action = 'overlay'
    for r in glue:
        r.owner = owner_map.get((r.va, r.ln, r.sha16), '?')
        if r.va == 0x401a0000:
            r.action = 'drop_link81_core'
        elif r.va < 0x40200000:
            raise SystemExit(f'unexpected glue sub-0x402 record {r.va:#x}+{r.ln}')
        else:
            r.action = 'overlay'

    # route overlay records on page-level-protected pages to the module shadow patches
    for r in all_recs:
        if r.action == 'overlay' and (r.va & ~0xFFF) in RISKY_PAGES:
            assert (r.va & ~0xFFF) == ((r.va + r.ln - 1) & ~0xFFF), hex(r.va)
            r.action = 'shadow_patch'

    # snapshot the unmodified mask03 review image (before adaptation edits)
    ref_records = [(r.va, r.ln, bytes(r.patched)) for r in all_recs]

    # ---- adaptation: retarget fallback branches inside overlay records ----
    retargets = [
        (0x40942E9C, 0x401DE4B0, MENU_PAGE_VENEER, 'menu_page fallback -> Fenestra menu_page veneer'),
        (0x409D822C, 0x401DE680, MENU_TEXT_VENEER, 'menu_text fallback -> Fenestra menu_text veneer'),
    ]
    retarget_log = []
    for addr, old_target, new_target, desc in retargets:
        hit = [r for r in all_recs if r.va <= addr < r.va + r.ln and r.action == 'overlay']
        assert len(hit) == 1, (hex(addr), len(hit))
        r = hit[0]; at = addr - r.va
        old = bytes(r.patched[at:at + 4])
        assert old == enc_b(addr, old_target), (hex(addr), old.hex(), enc_b(addr, old_target).hex())
        r.patched[at:at + 4] = enc_b(addr, new_target)
        retarget_log.append(dict(addr=hex(addr), old_target=hex(old_target), new_target=hex(new_target),
                                 old_bytes=old.hex(), new_bytes=enc_b(addr, new_target).hex(), desc=desc))

    # ---- adaptation: W2 endpoint record ----
    w2_rec = None
    if args.w2_end is not None and not args.no_w2:
        o = eg_off(W2_SITE_VA)
        orig = stock[o:o + 8]
        assert orig == enc_w2_endpoint(W2_STOCK_END), (orig.hex(), enc_w2_endpoint(W2_STOCK_END).hex())
        w2_rec = Rec(W2_SITE_VA, 8, hashlib.sha256(orig).hexdigest()[:16], enc_w2_endpoint(args.w2_end), 'shared')
        w2_rec.owner = '30-menus/w2'; w2_rec.action = 'overlay'

    # ---- build FNOR entries and shadow pages ----
    shadow = {va: bytearray(4096) for va in SHADOW_PAGES}
    page_patches = []
    for r in all_recs:
        if r.action == 'shadow_patch':
            assert r.ln == 4, (hex(r.va), r.ln)
            page_patches.append((r.va & ~0xFFF, r.va & 0xFFF, struct.unpack('<I', r.patched)[0]))
    page_patches.sort()
    for r in all_recs:
        if r.action != 'shadow':
            continue
        for i, b in enumerate(r.patched):
            va = r.va + i
            page = va & ~0xFFF
            assert page in shadow, hex(va)
            shadow[page][va & 0xFFF] = b

    # Data-segment records (runtime VA >= 0xA0000000) are emitted as FNOR v2 LIVE_DATA entries
    # (nor_offset = runtime VA, flags = 2): their flash-side window VA (>= 0x448D7000) is not a
    # valid auto-apply SOLID target (QEMU: FX_STATE -> module bind fails), while LIVE_DATA is proven.
    groups = {'shared': [], 'video': [], 'photo': []}
    live_converted = 0
    runtime_cave = load_runtime_cave()
    cave_original_spans = 0
    for r in all_recs:
        if r.action != 'overlay':
            continue
        o = eg_off(r.va)
        if r.va >= 0xA0000000:
            assert 0xA00000000 <= r.va and r.va + r.ln <= 0xA40000000, hex(r.va)
            orig = stock[o:o + r.ln]
            # RFC: only patch bytes whose XOR mask is nonzero. Zero-mask bytes are left untouched
            # (some runtime-initialised data bytes differ from stock at bind time: QEMU found
            # 0xa028290a0 bytes 28/60/92/108 turn 0x00->0x01; including them breaks original_sha).
            mask = bytes(a ^ b for a, b in zip(orig, r.patched))
            i = 0
            while i < r.ln:
                if mask[i] == 0:
                    i += 1
                    continue
                j = i
                while j < r.ln and mask[j] != 0:
                    j += 1
                add_span(groups, r.source, r.va + i, bytes(r.patched[i:j]), orig[i:j], 2)
                i = j
            live_converted += 1
            continue
        nor_off = NOR_BASE_OFF + o
        win_va = 0x40000000 + nor_off
        assert 0x40200000 <= win_va and win_va + r.ln <= 0x45980000, hex(r.va)
        assert win_va < 0x448D7000, hex(r.va)
        orig_solid = runtime_cave_orig(runtime_cave, win_va, stock[o:o + r.ln])
        if orig_solid != stock[o:o + r.ln]:
            cave_original_spans += 1
        add_span(groups, r.source, nor_off, bytes(r.patched), orig_solid, 0)
    if w2_rec is not None:
        o = eg_off(w2_rec.va)
        add_span(groups, 'shared', NOR_BASE_OFF + o, bytes(w2_rec.patched), stock[o:o + w2_rec.ln], 0)

    sys.path.insert(0, str(args.fenestra_src / 'host'))
    from nor_file import pack_nor, FNOR_VERSION_2, FNOR_ENTRY_LIVE_DATA

    target_sha = bytes.fromhex(stock_sha)
    fnor_files = {}
    all_spans = []
    for name in ('shared', 'video', 'photo'):
        entries = sorted(groups[name], key=lambda e: (1 if (e[3] & 2) else 0, e[0]))
        if not entries:
            continue
        ver = FNOR_VERSION_2 if any(e[3] & 2 for e in entries) else 1
        blob = pack_nor(target_sha, entries, version=ver)
        fnor_name = f'zfvpmods-{name}.nor'
        (out_dir / fnor_name).write_bytes(blob)
        fnor_files[name] = dict(file=fnor_name, bytes=len(blob), sha256=sha256(blob), entries=len(entries))
        for e in entries:
            flags = e[3]
            all_spans.append((e[0], e[0] + len(e[1]), name, flags))

    # non-overlap check across all emitted NOR spans (same kind)
    nor_spans = sorted(s for s in all_spans if not (s[3] & 2))
    for a, b in zip(nor_spans, nor_spans[1:]):
        assert a[1] <= b[0], ('overlap', a, b)
    live_spans = sorted(s for s in all_spans if s[3] & 2)
    for a, b in zip(live_spans, live_spans[1:]):
        assert a[1] <= b[0], ('live overlap', a, b)

    # ---- shadow_pages.h ----
    lines = ['/* Auto-generated by plugin/zf-vpmods/tools/build_assets.py. Do not edit. */',
             '#ifndef ZFVP_SHADOW_PAGES_H', '#define ZFVP_SHADOW_PAGES_H', '#include <stdint.h>',
             f'#define ZFVP_SHADOW_PAGE_COUNT {len(SHADOW_PAGES)}u',
             'typedef struct { uint64_t va; uint32_t words[1024]; } zfvp_shadow_page;',
             'static const zfvp_shadow_page zfvp_shadow_pages[ZFVP_SHADOW_PAGE_COUNT] = {']
    for va in SHADOW_PAGES:
        data = bytes(shadow[va])
        words = struct.unpack('<1024I', data)
        lines.append('  { %du, {' % va)
        for i in range(0, 1024, 8):
            lines.append('    ' + ','.join('0x%08xu' % w for w in words[i:i + 8]) + ',')
        lines.append('  } },')
    lines += ['};', 'typedef struct { uint64_t page_va; uint64_t site_va; uint64_t target_va; uint32_t opcode; } zfvp_hook_page;',
              '#define ZFVP_HOOK_PAGE_COUNT 2u',
              'static const zfvp_hook_page zfvp_hook_pages[ZFVP_HOOK_PAGE_COUNT] = {',
              '  { %du, %du, %du, %du },' % (0x403E4000, HOOK_MENU_PAGE_VA, MENU_PAGE_TARGET, struct.unpack('<I', enc_b(HOOK_MENU_PAGE_VA, MENU_PAGE_TARGET))[0]),
              '  { %du, %du, %du, %du },' % (0x40338000, HOOK_MENU_TEXT_VA, MENU_TEXT_LOCALIZATION_HANDLER, struct.unpack('<I', enc_b(HOOK_MENU_TEXT_VA, MENU_TEXT_LOCALIZATION_HANDLER))[0]),
              '};',
              'typedef struct { uint64_t page_va; uint32_t offset; uint32_t word; } zfvp_page_patch;',
              f'#define ZFVP_PAGE_PATCH_COUNT {len(page_patches)}u',
              'static const zfvp_page_patch zfvp_page_patches[ZFVP_PAGE_PATCH_COUNT] = {',
              *['  { %du, %du, %du },' % (a, b, c) for a, b, c in page_patches],
              '};', '#endif', '']
    (out_dir / 'shadow_pages.h').write_text('\n'.join(lines), encoding='utf-8')

    # ---- verification vs reference mask03 patched image ----
    ref = bytearray(stock)
    for va, ln, patched in ref_records:
        o = eg_off(va); ref[o:o + ln] = patched
    if w2_rec is not None:
        # reference includes W2 endpoint patch too
        o = eg_off(W2_SITE_VA); ref[o:o + 8] = enc_w2_endpoint(args.w2_end)
    our = bytearray(stock)
    expected_diff_events = []
    for r in all_recs:
        o = eg_off(r.va)
        if r.action in ('overlay', 'shadow_patch'):
            our[o:o + r.ln] = r.patched
        elif r.action == 'shadow':
            page = r.va & ~0xFFF
            for i, b in enumerate(r.patched):
                oo = eg_off((r.va & ~0xFFF) + (r.va & 0xFFF))  # not used
            our[o:o + r.ln] = r.patched  # same as ref
        elif r.action in ('hook_module_page', 'hook_module_text'):
            our[o:o + r.ln] = r.patched  # module writes equivalent branch at runtime
        # dropped actions: keep stock in our image
    if w2_rec is not None:
        o = eg_off(W2_SITE_VA); our[o:o + 8] = w2_rec.patched

    # enumerate diff spans
    diffs = []
    i = 0; n = len(stock)
    while i < n:
        if our[i] != ref[i]:
            j = i
            while j < n and our[j] != ref[j]:
                j += 1
            diffs.append((i, j))
            i = j
        else:
            i += 1
    # classify diff spans by account: must be inside dropped records or retargeted bytes
    dropped_ranges = []
    for r in all_recs:
        if r.action.startswith('drop_'):
            o = eg_off(r.va); dropped_ranges.append((o, o + r.ln, r.action))
    retarget_ranges = [(eg_off(a), eg_off(a) + 4, 'retarget') for a, _, _, _ in retargets]
    unexplained = []
    explanation = {}
    for a, b in diffs:
        kinds = []
        for lo, hi, tag in dropped_ranges:
            if a < hi and lo < b:
                kinds.append(tag)
        for lo, hi, tag in retarget_ranges:
            if a < hi and lo < b:
                kinds.append(tag)
        if not kinds:
            unexplained.append((a, b))
        for k in kinds:
            explanation[k] = explanation.get(k, 0) + 1
    # byte-level rule: every diff byte must be covered
    unexplained_bytes = 0
    for a, b in unexplained:
        unexplained_bytes += b - a

    counts = {}
    by_source_action = {}
    for r in all_recs:
        k = f'{r.source}:{r.action}'
        by_source_action[k] = by_source_action.get(k, 0) + 1
        counts[r.action] = counts.get(r.action, 0) + 1

    receipt = dict(
        schema='zf-vpmods-assets/v1',
        inputs=dict(stock_eg=str(args.stock_eg), stock_eg_sha256=stock_sha,
                     zfm_sha256=sha256((args.zf_mods_src / 'app/embedded/zf-mods-library.zfm').read_bytes()),
                     fenestra_tag='v1.0.0-zf-c301'),
        selection=dict(banks=['base-essentials', 'photo-shooting', 'video-log'], glue_mask=3,
                       w2_patch=(None if w2_rec is None else dict(va=hex(W2_SITE_VA), old=enc_w2_endpoint(W2_STOCK_END).hex(),
                                                                  new=enc_w2_endpoint(args.w2_end).hex(), target=hex(args.w2_end)))),
        record_counts=counts,
        by_source_action=by_source_action,
        dropped_owners={},
        hook_sites=[dict(va=hex(HOOK_MENU_PAGE_VA), target=hex(MENU_PAGE_TARGET), bytes=enc_b(HOOK_MENU_PAGE_VA, MENU_PAGE_TARGET).hex()),
                    dict(va=hex(HOOK_MENU_TEXT_VA), target=hex(MENU_TEXT_LOCALIZATION_HANDLER), bytes=enc_b(HOOK_MENU_TEXT_VA, MENU_TEXT_LOCALIZATION_HANDLER).hex())],
        retargets=retarget_log,
        shadow_pages=[hex(v) for v in SHADOW_PAGES],
        shadow_pages_sha256={hex(v): sha256(bytes(shadow[v])) for v in SHADOW_PAGES},
        fnor=fnor_files,
        span_chunk_bytes=MAX_ENTRY_BYTES,
        runtime_cave_orig=dict(window_lo='0x408d3ef0', window_hi='0x40c00000', base='0xff',
                               override_bytes=len(runtime_cave[3]) if runtime_cave else 0,
                               records_with_runtime_orig=cave_original_spans),
        live_data_entries=live_converted, w2_patch_enabled=w2_rec is not None,
        verification=dict(diff_spans=len(diffs), diff_bytes=sum(b - a for a, b in diffs),
                          unexplained_spans=len(unexplained), unexplained_bytes=unexplained_bytes,
                          first_unexplained=[(hex(a), hex(b)) for a, b in unexplained[:10]],
                          explanation=explanation),
    )
    do = {}
    for r in all_recs:
        if r.action.startswith('drop_'):
            do[r.owner] = do.get(r.owner, 0) + 1
    receipt['dropped_owners'] = do
    (out_dir / 'build_receipt.json').write_text(json.dumps(receipt, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    print(json.dumps({k: receipt[k] for k in ('record_counts', 'by_source_action', 'dropped_owners', 'fnor', 'verification')}, ensure_ascii=False, indent=1))
    if unexplained:
        print('UNEXPLAINED DIFFS', unexplained[:5])
        return 2
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
