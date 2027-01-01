#!/usr/bin/env python3
"""Independent verification of emitted FNOR overlays + shadow pages against Fenestra v1.0 rules."""
import sys, json, struct, hashlib, os
from pathlib import Path
ROOT = Path(__file__).resolve().parents[3]
FEN = ROOT / 'tmp/zf-c64-slots-work/fenestra-v1'
sys.path.insert(0, str(FEN / 'host'))
sys.path.insert(0, str(ROOT / 'tmp/zf-c64-slots-work/pydeps'))
import nor_file

def sha(b): return hashlib.sha256(b).hexdigest()


def load_runtime_cave():
    p = Path(__file__).resolve().parent / 'runtime_cave_orig.json'
    if not p.is_file():
        return None
    d = json.loads(p.read_text(encoding='utf-8'))
    return (int(d['window_lo'], 16), int(d['window_hi'], 16), int(d['base']),
            {int(k, 16): int(v) for k, v in d['bytes'].items()})


def expected_orig(stock, file_off, n, win_va, is_live, cave):
    orig = stock[file_off:file_off + n]
    if not is_live and cave is not None:
        lo, hi, base, ov = cave
        if lo <= win_va and win_va + n <= hi:
            orig = bytes(ov.get(win_va + i, base) for i in range(n))
    return orig

def protected_ranges():
    from inspect_nor_resource import verify_nor_resource
    from inspect_nor_cpu import verify_nor_cpu, merge_byte_ranges
    from inspect_card_format import inspect_card_format
    from inspect_nvm_guard import inspect_nvm_guard
    from displaced import SITES as D
    from build_port_core import standard_core_hooks
    old = os.getcwd(); os.chdir(FEN)
    data = (ROOT / 'tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin').read_bytes()
    def I(x): return int(x, 16) if isinstance(x, str) else int(x)
    res = verify_nor_resource('zf-c301', data); cpu = verify_nor_cpu('zf-c301', data)
    cf = inspect_card_format('zf-c301', data); nv = inspect_nvm_guard('zf-c301', data)
    hooks = standard_core_hooks('zf-c301'); d16 = set(D['zf-c301'].values())
    routes = [(s, I(n)) for n, s in hooks.items()]
    extra = [res['site'], res['site2'], res['site3'], res['copy_submit'], cpu['callback_wrapper'],
             cpu['mmu_unmap'], cpu['mmu_map'], cpu['mmu_protect'], cf['format_site'], cf['format_mbr_site'],
             nv['write_schema_site'], nv['read_schema_site'], nv['write_block_site'], nv['read_block_site'], nv['erase_block_site']]
    routes += [(None, I(s)) for s in extra]
    rr = [(s, s + (16 if s in d16 else 4)) for _, s in routes]
    rs = [(res['getter'], res['getter'] + 20), (res['getter2'], res['getter2'] + 0x44), (res['inner'], res['inner'] + 40),
          (res['describe'], res['describe'] + 128), (res['describe_inner'], res['describe_inner'] + 236),
          (res['descriptor'], res['descriptor'] + 56), (res['group'], res['group'] + 64),
          (res['bank_select'], res['bank_select'] + 128), (res['copy_submit'], res['copy_submit'] + 0x108),
          (res['copy_xlate'], res['copy_xlate'] + 0x80), (res['copy_wait'], res['copy_wait'] + 0x80),
          (res['copy_event_wait'], res['copy_event_wait'] + 0x40)]
    os.chdir(old)
    return merge_byte_ranges([*cpu['protected_ranges'], *rs, *rr])

def parse_nor(blob):
    magic, ver, hb, flags, tgt, psha, fbytes, count, resv = nor_file.FNOR_HEADER.unpack_from(blob, 0)
    assert magic == b'FNOR' and hb == 96 and fbytes == len(blob)
    assert hashlib.sha256(blob[96:]).digest() == psha
    entries = []
    for i in range(count):
        nor_off, pay_off, nbytes, eflags, osha, r = nor_file.FNOR_ENTRY.unpack_from(blob, hb + i * 64)
        payload = blob[pay_off:pay_off + nbytes]
        entries.append(dict(nor_offset=nor_off, flags=eflags, orig_sha=osha, payload=payload, payload_off=pay_off))
    return dict(version=ver, flags=flags, target=tgt, entries=entries)

def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'plugin/zf-vpmods/build/v1'
    stock = (ROOT / 'tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin').read_bytes()
    assert sha(stock) == '6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08'
    prot = protected_ranges()
    cave = load_runtime_cave()
    all_entries = []
    report = dict(files={}, checks=[], failures=[])
    for name in ('shared', 'video', 'photo'):
        blob = (out / f'zfvpmods-{name}.nor').read_bytes()
        p = parse_nor(blob)
        assert p['target'] == bytes.fromhex('6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08')
        live_n = 0
        for e in p['entries']:
            nor_off = e['nor_offset']; n = len(e['payload'])
            assert e['flags'] & 1, e['flags']
            is_live = bool(e['flags'] & 2)
            if is_live:
                assert p['version'] >= 2
                win_va = nor_off
                assert 0xA00000000 <= win_va and win_va + n <= 0xA40000000, hex(win_va)
                file_off = win_va - 0x9FE091000
                live_n += 1
            else:
                win_va = 0x40000000 + nor_off
                assert 0x40200000 <= win_va and win_va + n <= 0x45980000, hex(win_va)
                assert win_va < 0x448D7000, ('data-image flash span must be LIVE_DATA', hex(win_va))
                file_off = nor_off - 0x160000
            orig = expected_orig(stock, file_off, n, win_va, is_live, cave)
            assert len(orig) == n
            assert hashlib.sha256(orig).digest() == e['orig_sha'], (name, hex(nor_off))
            all_entries.append(dict(file=name, win_va=win_va, nor_off=nor_off, n=n, payload=e['payload'], flags=e['flags'], live=is_live))
        report['files'][name] = dict(bytes=len(blob), sha256=sha(blob), entries=len(p['entries']), live_entries=live_n, version=p['version'])
    for is_live in (False, True):
        sp = sorted((e for e in all_entries if e['live'] == is_live), key=lambda e: e['nor_off'])
        for a, b in zip(sp, sp[1:]):
            assert a['nor_off'] + a['n'] <= b['nor_off'], (a, b)
    # overlap protected byte-level and page-level (NOR SOLID spans; LIVE_DATA VAs are checked against RAM bounds above)
    byte_hits = []; page_hits = {}
    for e in all_entries:
        if e['live']:
            continue
        a = e['win_va']; b = a + e['n']
        for c, d in prot:
            if a < d and c < b:
                byte_hits.append((hex(a), hex(b), hex(c), hex(d)))
            if (a & ~0xfff) < d and c < ((b + 0xfff) & ~0xfff):
                pg = a & ~0xfff
                if pg != ((b - 1) & ~0xfff):
                    pg = None
                else:
                    page_hits.setdefault(pg, set()).add((c, d))
    pages = sorted({e['win_va'] & ~0xfff for e in all_entries if not e['live']})
    report['entries_total'] = len(all_entries)
    report['live_data_entries'] = sum(1 for e in all_entries if e['live'])
    report['solid_entries'] = sum(1 for e in all_entries if not e['live'])
    report['distinct_4k_pages'] = len(pages)
    report['byte_level_protected_overlaps'] = len(byte_hits)
    report['sample_byte_hits'] = byte_hits[:10]
    report['page_level_protected_pages'] = [(hex(k), [(hex(c), hex(d)) for c, d in sorted(v)]) for k, v in sorted(page_hits.items())]
    report['checks'].append('entry orig sha / sorted / non-overlap / target / payload_sha PASS')
    print(json.dumps(report, indent=1, ensure_ascii=False))
    if byte_hits:
        print('FAIL byte-level protected overlaps')
        return 2
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
