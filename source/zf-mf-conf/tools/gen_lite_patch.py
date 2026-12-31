#!/usr/bin/env python3
"""Generate lite_patch.h for the Fenestra v1.0 Zf zf-mf-conf module.

Design (2027-01-01 lite):
  - 4 stock code sites are patched with camera.nor.redirect/v1 spans (4 B each,
    DDR in-place, exact byte granularity; original/replacement SHA-256 static).
  - Helper + threshold + pointer slots live in a module-owned core.memory page
    (8191 B allocation, 4 KiB aligned) mapped executable at LITE_CAVE_VA
    (0x48200000) in every active RTOS mmu root via rtos.mappings MAP_ROOT.
  - state_native is patched into the mapped page at +0x100 at runtime.

Inputs pinned by SHA-256:
  - stock Zf C3.01 EG application (79,144,341 B, sha 6891edd2...)
  - src/v1.0-lite/legacy_native_blocks.bin (312 B, sha 2f82f7ef...): the old
    helper (248 B) + threshold (64 B) blocks from the v0.x stocklike blob.
"""
from pathlib import Path
import argparse
import hashlib
import struct

HERE = Path(__file__).resolve().parent.parent
ROOT = HERE.parent.parent
EG = ROOT / "firmware" / "official_Zf_firmware_archives" / "decrypt" / "EGZF301.BIN"
OUT = HERE / "src" / "v1.0-lite" / "lite_patch.h"
LEGACY_BLOCKS = HERE / "src" / "v1.0-lite" / "legacy_native_blocks.bin"

EG_SHA256 = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
LEGACY_BLOCKS_SHA256 = "2f82f7ef2a443c7d9600db878d2d4f385f07d16165238dd68ad22b92a40c45e7"
BASE = 0x40160000
NOR_MAPPED = 0x40000000
CAVE_VA = 0x48200000
CAVE_BYTES = 0x340

SITES = [
    (0x40e10c8c, 0x3500032a, "b", 0x300),
    (0x40db1da0, 0x9400fd94, "bl", 0x200),
    (0x40db1da8, 0x9400fd92, "bl", 0x200),
    (0x40db20d0, 0x9400fcc8, "bl", 0x200),
]
THRESHOLD_PATCHES = [
    (0x30, 0x40e10cf0),
    (0x3c, 0x40e10c90),
]


def enc_branch(pc: int, target: int, is_bl: bool) -> int:
    delta = target - pc
    if delta & 3:
        raise ValueError(f"unaligned branch {pc:#x}->{target:#x}")
    if delta >= (1 << 27) or delta < -(1 << 27):
        raise ValueError(f"branch out of range {pc:#x}->{target:#x} ({delta:#x})")
    imm26 = (delta >> 2) & 0x03ffffff
    return (0x94000000 if is_bl else 0x14000000) | imm26


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def carr(b: bytes, per_line: int = 12) -> str:
    items = ["0x%02x" % x for x in b]
    lines = [", ".join(items[i:i + per_line]) for i in range(0, len(items), per_line)]
    return ",\n    ".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--firmware", default=str(EG), help="stock Zf C3.01 EG application image")
    ap.add_argument("--output", default=str(OUT), help="generated C header path")
    args = ap.parse_args()
    eg_path = Path(args.firmware)
    out_path = Path(args.output)

    eg = eg_path.read_bytes()
    blocks = LEGACY_BLOCKS.read_bytes()
    if len(eg) == 79144343:
        eg = eg[:79144341]
    if len(eg) != 79144341 or sha(eg) != EG_SHA256:
        raise SystemExit("stock EG sha mismatch or wrong length: " + sha(eg))
    if len(blocks) != 312 or sha(blocks) != LEGACY_BLOCKS_SHA256:
        raise SystemExit("legacy native blocks sha mismatch: " + sha(blocks))

    helper = blocks[:0xF8]
    threshold = bytearray(blocks[0xF8:0x138])
    for off, target in THRESHOLD_PATCHES:
        va = CAVE_VA + 0x300 + off
        word = enc_branch(va, target, False)
        struct.pack_into("<I", threshold, off, word)
        print(f"threshold patch {va:#x} -> {target:#x}: {word:#010x}")

    template = bytearray(CAVE_BYTES)
    struct.pack_into("<Q", template, 0x118, CAVE_VA + 0x100)
    template[0x200:0x200 + 0xF8] = helper
    template[0x300:0x300 + 0x40] = bytes(threshold)

    site_rows = []
    for va, orig_word, kind, target_off in SITES:
        o = eg[va - BASE:va - BASE + 4]
        if struct.unpack("<I", o)[0] != orig_word:
            raise SystemExit(f"stock word mismatch at {va:#x}: {o.hex()}")
        target = CAVE_VA + target_off
        orig_bytes = struct.pack("<I", orig_word)
        repl_word = enc_branch(va, target, kind == "bl")
        repl_bytes = struct.pack("<I", repl_word)
        print(f"site {va:#x}: {orig_word:#010x} -> {repl_word:#010x} ({kind} {target:#x})")
        site_rows.append((va, orig_word, repl_word, hashlib.sha256(orig_bytes).digest(),
                          hashlib.sha256(repl_bytes).digest()))

    lines = []
    lines.append("#ifndef MF_LITE_PATCH_H")
    lines.append("#define MF_LITE_PATCH_H")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append(f"#define LITE_NOR_MAPPED 0x{NOR_MAPPED:x}ULL")
    lines.append(f"#define LITE_CAVE_VA 0x{CAVE_VA:x}ULL")
    lines.append("#define LITE_CAVE_PAGE_BYTES 4096u")
    lines.append(f"#define LITE_CAVE_BYTES 0x{CAVE_BYTES:x}u")
    lines.append("")
    lines.append("static const uint8_t LITE_CAVE_TEMPLATE[LITE_CAVE_BYTES] = {")
    lines.append("    " + carr(bytes(template)))
    lines.append("};")
    lines.append("")
    lines.append("typedef struct {")
    lines.append("    uint64_t va, source_offset;")
    lines.append("    uint32_t original_word, replacement_word;")
    lines.append("    uint8_t original_sha256[32], replacement_sha256[32];")
    lines.append("} LiteSitePatch;")
    lines.append("")
    lines.append("static const LiteSitePatch LITE_SITES[4] = {")
    for va, ov, rv, osha, rsha in site_rows:
        lines.append("    {")
        lines.append(f"        0x{va:x}ULL, 0x{va - NOR_MAPPED:x}ULL, 0x{ov:08x}u, 0x{rv:08x}u,")
        lines.append("        {" + ", ".join("0x%02x" % b for b in osha) + "},")
        lines.append("        {" + ", ".join("0x%02x" % b for b in rsha) + "}")
        lines.append("    },")
    lines.append("};")
    lines.append("")
    lines.append("#endif")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("wrote", out_path)
    print("template sha256:", sha(bytes(template)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
