#!/usr/bin/env python3
"""Assemble src/v1.0/cave.S at the fixed cave VA and generate focal_patch.h.

Steps (offline, deterministic):
  1. clang --target=aarch64-none-elf -c cave.S ; ld.lld -T cave.ld ; llvm-objcopy -O binary
  2. replace the .inst sentinel branches (0xb0000000 + id) with real B encodings
     to the stock continuation addresses;
  3. verify the three 4-byte stock code sites against the pinned stock EG image
     and encode the B instructions that redirect them into the cave;
  4. write src/v1.0/focal_patch.h (template bytes + site table + SHA-256 pins)
     and a JSON receipt.

Usage:
  python plugin/zf-focal-length/tools/gen_cave.py \
    --stock-eg tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin \
    --out plugin/zf-focal-length/src/v1.0/focal_patch.h
"""
from __future__ import annotations
import argparse, hashlib, json, os, struct, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
SRC = HERE / "src" / "v1.0"
ROOT = HERE.parent.parent
STOCK_SHA = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
CODE_BASE = 0x40160000
CAVE_VA = 0x48300000
STATE_OFF = 0x800
PAGE_BYTES = 4096
NOR_MAPPED = 0x40000000

# stock continuation addresses for the cave's absolute branches (id -> target)
STOCK_TARGETS = {
    1: 0x40428af8,
    2: 0x40428b00,
    3: 0x40428bd8,
    4: 0x40443360,
    5: 0x404433dc,
    6: 0x40443430,
    7: 0x40443450,
}
SITE_IDS = {0x40428af4: 1, 0x4044335c: 2, 0x4044342c: 3}   # site -> cave entry id
CAVE_ENTRY = {1: "A_trampoline", 2: "B_trampoline", 3: "C_trampoline"}


def find_tool(name: str) -> str:
    for cand in (
        os.environ.get("FENESTRA_" + name.upper()),
        "C:/Program Files/LLVM/bin/" + name + ".exe",
        name,
    ):
        if not cand:
            continue
        p = Path(cand)
        if p.is_file():
            return str(p)
        for d in os.environ.get("PATH", "").split(os.pathsep):
            q = Path(d) / (name + (".exe" if os.name == "nt" else ""))
            if q.is_file():
                return str(q)
    raise SystemExit("tool not found: " + name)


def enc_b(pc: int, target: int, is_bl: bool = False) -> int:
    delta = target - pc
    if delta & 3 or delta >= (1 << 27) or delta < -(1 << 27):
        raise SystemExit(f"branch out of range {pc:#x} -> {target:#x}")
    return (0x94000000 if is_bl else 0x14000000) | ((delta >> 2) & 0x03FFFFFF)


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def carr(b: bytes, per_line: int = 12) -> str:
    items = ["0x%02x" % x for x in b]
    return ",\n    ".join(", ".join(items[i:i + per_line]) for i in range(0, len(items), per_line))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--stock-eg", type=Path, default=ROOT / "tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin")
    ap.add_argument("--out", type=Path, default=SRC / "focal_patch.h")
    ap.add_argument("--receipt", type=Path)
    ap.add_argument("--keep-dir", type=Path, help="optional directory to keep cave.elf/cave.bin")
    a = ap.parse_args()

    stock = a.stock_eg.read_bytes()
    if sha(stock) != STOCK_SHA:
        raise SystemExit("stock EG sha mismatch")

    clang, lld, objcopy = find_tool("clang"), find_tool("ld.lld"), find_tool("llvm-objcopy")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        ld = td / "cave.ld"
        ld.write_text(
            "SECTIONS {\n  . = 0x%x;\n  .text : { *(.text) }\n}\n" % CAVE_VA,
            encoding="utf-8")
        obj, elf, raw = td / "cave.o", td / "cave.elf", td / "cave.bin"
        subprocess.run([clang, "--target=aarch64-none-elf", "-c", str(SRC / "cave.S"),
                        "-o", str(obj)], check=True)
        subprocess.run([lld, "-T", str(ld), str(obj), "-o", str(elf)], check=True)
        subprocess.run([objcopy, "-O", "binary", "--only-section=.text", str(elf), str(raw)],
                       check=True)
        blob = bytearray(raw.read_bytes())
        nm = find_tool("llvm-nm")
        nm_out = subprocess.run([nm, "-n", str(elf)], check=True, capture_output=True, text=True).stdout
        if a.keep_dir:
            a.keep_dir.mkdir(parents=True, exist_ok=True)
            (a.keep_dir / "cave.elf").write_bytes(elf.read_bytes())
            (a.keep_dir / "cave.bin").write_bytes(bytes(blob))

    if len(blob) > STATE_OFF:
        raise SystemExit(f"cave code {len(blob):#x} overlaps state at {STATE_OFF:#x}")
    # patch sentinel absolute branches
    sentinels = 0
    for off in range(0, len(blob), 4):
        w = struct.unpack_from("<I", blob, off)[0]
        pc = CAVE_VA + off
        if (w & 0xFFFF0000) == 0xB0000000:
            sid = w & 0xFFFF
            if sid not in STOCK_TARGETS:
                raise SystemExit(f"unknown B sentinel id {sid} at {pc:#x}")
            struct.pack_into("<I", blob, off, enc_b(pc, STOCK_TARGETS[sid], False))
            sentinels += 1
        elif (w & 0xFFFF0000) == 0xB1000000:
            raise SystemExit(f"unexpected BL sentinel at {pc:#x}")
    if sentinels != 9:
        raise SystemExit(f"expected 9 B sentinels, saw {sentinels}")
    # pad template to 16 bytes
    pad = (-len(blob)) & 15
    blob += b"\x00" * pad

    # site patches
    sites = []
    for va, sid in SITE_IDS.items():
        o = va - CODE_BASE
        orig = stock[o:o + 4]
        orig_word = struct.unpack("<I", orig)[0]
        target = CAVE_VA + {1: 0, 2: 0x6c, 3: 0xe8}[sid]   # entry offsets verified below
        sites.append((va, sid, orig_word, target))
    # derive entry offsets from the ELF symbol table (llvm-nm captured above)
    names = {}
    for line in nm_out.splitlines():
        parts = line.split()
        if len(parts) >= 3:
            names[parts[2]] = int(parts[0], 16)
    entry_va = {"A_trampoline": names.get("A_trampoline"), "B_trampoline": names.get("B_trampoline"),
                "C_trampoline": names.get("C_trampoline")}
    if entry_va["A_trampoline"] != CAVE_VA:
        raise SystemExit("A_trampoline must be at CAVE_VA")
    site_rows = []
    for va, sid, orig_word, _ in sites:
        entry = CAVE_ENTRY[sid]
        tgt = entry_va[entry]
        if tgt is None:
            raise SystemExit("missing symbol " + entry)
        repl_word = enc_b(va, tgt)
        orig_bytes = struct.pack("<I", orig_word)
        repl_bytes = struct.pack("<I", repl_word)
        site_rows.append((va, orig_word, repl_word, sha(orig_bytes), sha(repl_bytes), tgt))

    lines = []
    lines.append("/* generated by tools/gen_cave.py -- do not edit */")
    lines.append("#ifndef FOCAL_PATCH_H")
    lines.append("#define FOCAL_PATCH_H")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define FL_CAVE_VA 0x%xULL" % CAVE_VA)
    lines.append("#define FL_STATE_OFF 0x%xu" % STATE_OFF)
    lines.append("#define FL_PAGE_BYTES %du" % PAGE_BYTES)
    lines.append("#define FL_NOR_MAPPED 0x%xULL" % NOR_MAPPED)
    lines.append("#define FL_TEMPLATE_BYTES 0x%xu" % len(blob))
    lines.append("#define FL_SITE_COUNT %du" % len(site_rows))
    lines.append("")
    lines.append("static const uint8_t FL_TEMPLATE[FL_TEMPLATE_BYTES] = {")
    lines.append("    " + carr(bytes(blob)))
    lines.append("};")
    lines.append("")
    lines.append("typedef struct {")
    lines.append("    uint64_t va, source_offset;")
    lines.append("    uint32_t original_word, replacement_word;")
    lines.append("    uint8_t original_sha256[32], replacement_sha256[32];")
    lines.append("} FlSitePatch;")
    lines.append("")
    lines.append("static const FlSitePatch FL_SITES[FL_SITE_COUNT] = {")
    for va, ov, rv, osha, rsha, tgt in site_rows:
        lines.append("    {")
        lines.append("        0x%xULL, 0x%xULL, 0x%08xu, 0x%08xu, /* -> 0x%x */" %
                     (va, va - NOR_MAPPED, ov, rv, tgt))
        lines.append("        {" + ", ".join("0x%02x" % b for b in bytes.fromhex(osha)) + "},")
        lines.append("        {" + ", ".join("0x%02x" % b for b in bytes.fromhex(rsha)) + "},")
        lines.append("    },")
    lines.append("};")
    lines.append("")
    lines.append("#endif")
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    receipt = {
        "cave_va": hex(CAVE_VA), "state_off": hex(STATE_OFF),
        "template_bytes": len(blob), "template_sha256": sha(bytes(blob)),
        "sentinels_replaced": sentinels,
        "entries": {k: hex(v) for k, v in entry_va.items() if v is not None},
        "sites": [{"va": hex(va), "orig_word": "0x%08x" % ov, "repl_word": "0x%08x" % rv,
                   "target": hex(tgt), "orig_sha256": osha, "repl_sha256": rsha}
                  for va, ov, rv, osha, rsha, tgt in site_rows],
        "stock_sha256": STOCK_SHA,
        "cave_S_sha256": sha((SRC / "cave.S").read_bytes()),
    }
    if a.receipt:
        a.receipt.parent.mkdir(parents=True, exist_ok=True)
        a.receipt.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
