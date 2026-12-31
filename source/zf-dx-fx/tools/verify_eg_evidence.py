#!/usr/bin/env python3
"""Verify the Zf C3.01 EG evidence used by zf-dx-fx.

Checks, from the Ghidra-loaded Zf C3.01 EG ELF:
  1. target module identity in targets/zf-c301.json
  2. stock property getter/setter preimages at 0x410a1d54 / 0x410a205c
  3. the descriptor-table mapping of property keys 0x04002b0c (DX attribute)
     and 0x04002b13 (FX-area exemption) to their live u32 value cells
  4. pointer/type consistency with 0x40fdbc88's descriptor walk

Usage:
  python verify_eg_evidence.py --elf <Zf-C3.01-EG.analysis.elf>       --target-json <targets/zf-c301.json> --out <evidence.json>
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

EXPECTED_IDENTITY = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
GET_VA = 0x410A1D54
SET_VA = 0x410A205C
GET_PREIMAGE = "f37bbfa9f303002aecffff9720010036"
SET_PREIMAGE = "f60f1df8f55301a9f37b02a9165998d2"
GROUP_FLAG = 0x43DDD7C0
GROUP_BASE = 0x43DDD7D8
ENTRY_TYPE = 0x43DC37C8
ENTRY_PTR = 0x43DC37D0
GROUP = 0x2B
KEY_ATTR = 0x04002B0C
KEY_EXEMPT = 0x04002B13
ATTR_CELL = 0xA03E5CF88
EXEMPT_CELL = 0xA03E5CFA8


class ElfImage:
    def __init__(self, path: Path):
        self.raw = path.read_bytes()
        e_phoff = struct.unpack_from("<Q", self.raw, 0x20)[0]
        e_phentsize = struct.unpack_from("<H", self.raw, 0x36)[0]
        e_phnum = struct.unpack_from("<H", self.raw, 0x38)[0]
        self.segments = []
        for i in range(e_phnum):
            off = e_phoff + i * e_phentsize
            p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = \
                struct.unpack_from("<IIQQQQQQ", self.raw, off)
            if p_type == 1:
                self.segments.append((p_vaddr, p_offset, p_filesz))
        self.sha256 = hashlib.sha256(self.raw).hexdigest()

    def read(self, va: int, size: int) -> bytes:
        for vaddr, offset, filesz in self.segments:
            if vaddr <= va and va + size <= vaddr + filesz:
                return self.raw[offset + (va - vaddr): offset + (va - vaddr) + size]
        raise ValueError(f"VA {va:#x} (+{size}) not in a file-backed segment")

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.read(va, 4))[0]

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.read(va, 2))[0]

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.read(va, 8))[0]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--elf", required=True, type=Path)
    ap.add_argument("--target-json", required=True, type=Path)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()

    img = ElfImage(args.elf)
    result = {"elf": str(args.elf.resolve()), "elf_sha256": img.sha256, "checks": {}, "facts": {}}
    checks = result["checks"]

    target = json.loads(args.target_json.read_text(encoding="utf-8"))
    ident = target.get("module_identity", "")
    checks["target_identity"] = ident == EXPECTED_IDENTITY
    result["facts"]["target_identity"] = ident

    get_bytes = img.read(GET_VA, 16).hex()
    set_bytes = img.read(SET_VA, 16).hex()
    checks["getter_preimage"] = get_bytes == GET_PREIMAGE
    checks["setter_preimage"] = set_bytes == SET_PREIMAGE
    result["facts"]["getter_0x410a1d54_16b"] = get_bytes
    result["facts"]["setter_0x410a205c_16b"] = set_bytes

    flag = img.u32(GROUP_FLAG + GROUP * 0x30)
    base = img.u16(GROUP_BASE + GROUP * 0x30)
    count = img.u16(GROUP_BASE + 2 + GROUP * 0x30)
    checks["group_present"] = flag != 0
    checks["group_count_covers_keys"] = count > 0x13
    result["facts"]["group_0x2b"] = {"flag": flag, "base_index": base, "count": count}

    entries = {}
    for name, key, expect_cell in (("dx_attr_0x04002b0c", KEY_ATTR, ATTR_CELL),
                                   ("dx_exempt_0x04002b13", KEY_EXEMPT, EXEMPT_CELL)):
        idx = base + (key & 0xFF)
        etype = img.u32(ENTRY_TYPE + idx * 0x18)
        cell = img.u64(ENTRY_PTR + idx * 0x18)
        entries[name] = {"key": f"{key:#010x}", "group": (key >> 8) & 0xFF,
                         "idx": key & 0xFF, "table_index": idx, "type": etype,
                         "cell": f"{cell:#x}", "expected_cell": f"{expect_cell:#x}"}
        checks[f"{name}_type_is_u32"] = etype == 9
        checks[f"{name}_cell"] = cell == expect_cell
    result["facts"]["descriptor_entries"] = entries
    checks["key_pair_delta_7"] = (KEY_EXEMPT - KEY_ATTR) == 7

    passed = all(checks.values())
    result["verdict"] = "PASS" if passed else "FAIL"
    text = json.dumps(result, indent=2) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    print(text)
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
