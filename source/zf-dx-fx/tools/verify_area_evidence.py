#!/usr/bin/env python3
"""Verify Zf C3.01 effective-area property 0x1f24 facts used by zf-dx-fx v2.

Checks:
  - descriptor table entry for 0x1f24 (group 0x1f, idx 0x24): type 9 (u32),
    value cell 0xa03e5c248; mode key 0x1f8c (group 0x1f, idx 0x8c) cell 0xa03e5c3f8
  - geometry table 0x4102c31c: row 0 = 6048x4032 (FX 3:2), row 1 = 3984x2656
    (DX 3:2), row 4 = 6048x3400 (FX 16:9), row 5 = 3984x2240 (DX 16:9),
    row 8 = 4032x4032 (1:1)

Usage: python verify_area_evidence.py --elf <Zf-C3.01-EG.analysis.elf> --out <json>
"""
from __future__ import annotations
import argparse, json, struct
from pathlib import Path

GROUP_FLAG = 0x43DDD7C0
GROUP_BASE = 0x43DDD7D8
ENTRY_TYPE = 0x43DC37C8
ENTRY_PTR = 0x43DC37D0
GEOM_TABLE = 0xA029751D0
EXPECT = {
    "mode_0x1f8c": (0x1F, 0x8C, 0xA03E5C3F8),
    "effective_area_0x1f24": (0x1F, 0x24, 0xA03E5C248),
}
GEOM_EXPECT = {0: 0x0FC017A0, 1: 0x0A600F90, 4: 0x0D4817A0, 5: 0x08C00F90, 8: 0x0FC00FC0}

class Elf:
    def __init__(self, path: Path):
        self.raw = path.read_bytes()
        ph = struct.unpack_from("<Q", self.raw, 0x20)[0]
        es = struct.unpack_from("<H", self.raw, 0x36)[0]
        n = struct.unpack_from("<H", self.raw, 0x38)[0]
        self.segs = []
        for i in range(n):
            o = ph + i * es
            t, fl, off, va, pa, fs, ms, al = struct.unpack_from("<IIQQQQQQ", self.raw, o)
            if t == 1:
                self.segs.append((va, off, fs))
    def read(self, va: int, n: int) -> bytes:
        for v, o, f in self.segs:
            if v <= va and va + n <= v + f:
                return self.raw[o + va - v: o + va - v + n]
        raise ValueError(hex(va))
    def u32(self, a): return struct.unpack("<I", self.read(a, 4))[0]
    def u16(self, a): return struct.unpack("<H", self.read(a, 2))[0]
    def u64(self, a): return struct.unpack("<Q", self.read(a, 8))[0]

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--elf", required=True, type=Path)
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()
    e = Elf(a.elf)
    checks = {}
    facts = {"entries": {}, "geometry_first_u32": {}}
    for name, (g, idx, cell) in EXPECT.items():
        flag = e.u32(GROUP_FLAG + g * 0x30)
        base = e.u16(GROUP_BASE + g * 0x30)
        cnt = e.u16(GROUP_BASE + 2 + g * 0x30)
        l = base + idx
        typ = e.u32(ENTRY_TYPE + l * 0x18)
        ptr = e.u64(ENTRY_PTR + l * 0x18)
        facts["entries"][name] = {"group": hex(g), "idx": hex(idx), "flag": flag,
                                  "table_index": l, "type": typ, "cell": hex(ptr)}
        checks[name + "_present"] = flag != 0 and idx < cnt
        checks[name + "_type9"] = typ == 9
        checks[name + "_cell"] = ptr == cell
    for i, exp in GEOM_EXPECT.items():
        row = e.u64(GEOM_TABLE + i * 8)
        word = e.u32(row)
        facts["geometry_first_u32"][str(i)] = hex(word)
        checks[f"geometry_row_{i}"] = word == exp
    result = {"elf": a.elf.name, "checks": checks, "facts": facts,
              "verdict": "PASS" if all(checks.values()) else "FAIL"}
    text = json.dumps(result, indent=2) + "\n"
    if a.out:
        a.out.write_text(text, encoding="utf-8")
    print(text)
    return 0 if result["verdict"] == "PASS" else 1

if __name__ == "__main__":
    raise SystemExit(main())

