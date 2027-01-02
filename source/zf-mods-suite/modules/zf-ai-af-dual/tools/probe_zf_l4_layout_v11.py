#!/usr/bin/env python3
"""Byte-level Zf C3.01 L4 layout / grid-candidate recheck for v11."""
from __future__ import annotations
import argparse, hashlib, json, struct
from pathlib import Path
EG_BASE = 0x40160000
CHECKPOINTS = [
    (0x40DFFF24, 0xB94006A9, "ldr w9,[x21,#4] (staging copies source[1] to +4)"),
    (0x40DFFF34, 0x29002688, "stp w8,w9,[x20] (staging +0/+4)"),
    (0x40E0134C, 0xD288C819, "mov x25,#0x4640 (part 1/4 of 0x0A03924640)"),
    (0x40E01350, 0xF2A07259, "movk x25,#0x392,lsl #16"),
    (0x40E01354, 0xF2C00159, "movk x25,#0xa,lsl #32"),
    (0x40E01358, 0xF2E00019, "movk x25,#0,lsl #48"),
    (0x40E031D8, 0x91044329, "add x9,x25,#0x110 (secondary records)"),
    (0x40E031E0, 0x8B08212A, "add x10,x9,x8,lsl #8 (stride 0x100)"),
    (0x40E032B8, 0x3940232C, "ldrb w12,[x25,#8] (primary valid)"),
    (0x40E032EC, 0x39402729, "ldrb w9,[x25,#9] (secondary valid)"),
    (0x40E0BEEC, 0xD293A709, "mov x9,#0x9d38; movk ... -> 0x0A03929D38"),
    (0x40E0BEF4, 0xD293A80A, "mov x10,#0x9d40; movk ... -> 0x0A03929D40"),
    (0x40E0BF14, 0x39C00129, "ldrsb w9,[x9] (signed-byte read at 0x0A03929D38)"),
    (0x40E0BF1C, 0x39C0014A, "ldrsb w10,[x10] (signed-byte read at 0x0A03929D40)"),
    (0x40E0BF34, 0x39C0018C, "ldrsb w12,[x12] (signed-byte read near 0x0A03929D34)"),
    (0x40E0BF5C, 0x39C001AD, "ldrsb w13,[x13] (signed-byte read near 0x0A03929D3C)"),
    (0x40E08870, 0x39000113, "strb w19,[x8] (0xFF init at 0x0A03929D34)"),
    (0x40E08878, 0x39000133, "strb w19,[x9] (0xFF init at 0x0A03929D38)"),
    (0x40E08880, 0x39000153, "strb w19,[x10] (0xFF init at 0x0A03929D3C)"),
    (0x40E08888, 0x39000173, "strb w19,[x11] (0xFF init at 0x0A03929D40)"),
]
def sha(p):
    h=hashlib.sha256()
    with open(p,'rb') as f:
        for c in iter(lambda:f.read(1<<20), b''): h.update(c)
    return h.hexdigest()
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--eg', required=True, type=Path)
    ap.add_argument('--out', required=True, type=Path)
    a=ap.parse_args()
    data=a.eg.read_bytes()
    rows=[]; ok=True
    for va,want,desc in CHECKPOINTS:
        got=struct.unpack_from('<I', data, va-EG_BASE)[0]
        m=(got==want)
        ok = ok and m
        rows.append({'va':hex(va),'word':hex(got),'expected':hex(want),'match':m,'decoded':desc})
    receipt={
      'schema':'zf-ai-af-l4-layout-recheck/v1',
      'date':'2027-01-01',
      'eg':{'path':str(a.eg).replace('\\','/'),'bytes':len(data),'sha256':sha(a.eg)},
      'facts':{
        'l4_header_va':'0x0A03924640',
        'l4_staging_va':'0x0A039271A8',
        'l4_grid_rect_v10_candidate':'0x0A03929D38',
        'candidate_verdict':'REFUTED_AS_U16_4_GRID_RECT',
        'why':'0x40E08870..0x40E08888 store 0xFF bytes at 0x0A03929D34/38/3C/40 (4-byte stride), and 0x40E0BF14.. / 0x40E0C0BC.. read those addresses with ldrsb signed-byte loads; not a contiguous u16[4] rectangle.',
        'frame_id_plus_0x04_evidence':'MEDIUM_STRONG: staging filler copies source+4 to staging+4 (0x40DFFF24/34), 0x2B68 copy goes to L4 hdr; Z8 sync reads hdr+0x04; no direct [x25,#4] read observed in Zf FUN_40e00cc0.',
        'v11_handling':'pass NULL grid_rect4; DX falls back to coordinate-mismatch heuristic',
      },
      'checkpoints':rows,
      'all_checkpoints_match':ok,
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(receipt,indent=2)+'\n', encoding='utf-8')
    print('wrote',a.out,'match',ok)
    return 0 if ok else 1
if __name__ == '__main__':
    raise SystemExit(main())
