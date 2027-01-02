#!/usr/bin/env python3
"""Assemble cave.S at fixed VA 0x48100000 and emit firmware-free zf_lut_patch_table.h.

Verifies all 36 4-byte spans against stock Zf C3.01 EG and Fenestra v1.0 protected ranges.
"""
from __future__ import annotations

import hashlib
import json
import re
import struct
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MOD_ROOT = HERE.parent
SUITE_ROOT = MOD_ROOT.parent.parent
WS_ROOT = SUITE_ROOT.parent

CAVE_S = MOD_ROOT / "src" / "cave.S"
OUT_H = MOD_ROOT / "src" / "zf_lut_patch_table.h"
import os
STOCK_EG = Path(os.environ.get("ZF_EG_BIN", "eg.bin"))
FEN_PROFILE = Path(os.environ.get("FENESTRA_ROOT", "Fenestra")) / "targets" / "zf-c301.json"

CAVE_VA = 0x48100000
TABLE_VA = 0x48100800
CODE_BASE = 0x40160000

STR_STYLE_CLAMPS = (
    (0x40338F6C, 0xB940010B, 0x528176CB),
    (0x40339034, 0xB9400108, 0x528176C8),
    (0x40339070, 0xB940010A, 0x528176CA),
    (0x40339134, 0xB940010A, 0x528176CA),
    (0x40339228, 0xB9400108, 0x528176C8),
    (0x40339280, 0xB9400108, 0x528176C8),
    (0x40339324, 0xB940010A, 0x528176CA),
    (0x403393E8, 0xB940010A, 0x528176CA),
)

HOOK_SITES = (
    (0,  "pc_lv_stage0",        0x40E574AC, 0x4101D2B0, True),
    (1,  "pc_still_fe_stage0",  0x40E596A0, 0x4101E000, True),
    (2,  "pc_still_be_stage0",  0x40E6C20C, 0x4101E000, True),
    (3,  "mipu_lv_s1",          0x40E578D4, 0x4101D73C, True),
    (4,  "mipu_lv_s2",          0x40E57A14, 0x4101D980, True),
    (5,  "mipu_still_fe_s1",    0x40E5981C, 0x4101E670, True),
    (6,  "mipu_still_fe_s2",    0x40E599BC, 0x4101E924, True),
    (7,  "mipu_still_be_s1",    0x40E6C474, 0x4101E670, True),
    (8,  "mipu_still_be_s2",    0x40E6C62C, 0x4101E924, True),
    (9,  "png_asset_get_0",     0x40335C3C, 0x40338A1C, True),
    (10, "png_asset_get_1",     0x40335DC4, 0x40338A1C, True),
    (11, "jpeg_kick_0",         0x40C9CD7C, 0x40C0D5C0, True),
    (12, "jpeg_kick_1",         0x40C9CDC4, 0x40C0D5C0, True),
    (13, "lv_disp_task_sub",    0x402BF56C, 0x402D6394, False),
    (14, "lv_disp_submit",      0x402D6644, 0x402D9930, True),
    (15, "hud_assist_vis_0",    0x40431F10, 0x40417A24, True),
    (15, "hud_assist_vis_1",    0x4042FCF8, 0x40417A24, True),
    (15, "hud_assist_vis_2",    0x4043182C, 0x40417A24, True),
    (15, "hud_assist_vis_3",    0x4044430C, 0x40417A24, True),
    (15, "hud_assist_vis_4",    0x40444384, 0x40417A24, True),
    (15, "hud_assist_vis_5",    0x40444454, 0x40417A24, True),
    (16, "hud_assist_commit_0", 0x40444BD4, 0x4043674C, True),
    (17, "mipu_lv_aux",         0x40E57C10, 0x4101D870, True),
)


def encode_branch_u32(pc: int, target: int, link: bool) -> int:
    delta = target - pc
    assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27), f"out of range: {pc:#x} -> {target:#x}"
    op = 0x94000000 if link else 0x14000000
    return op | ((delta >> 2) & 0x03FFFFFF)


def load_fenestra_protected() -> list[tuple[str, int, int]]:
    fj = json.loads(FEN_PROFILE.read_text(encoding="utf-8"))
    sites: list[tuple[str, int, int]] = []

    def add(lbl: str, val: str):
        a = int(val, 16)
        if 0x40160000 <= a < 0x45980000:
            sites.append((lbl, a, a + 4))

    for k, v in fj["build"]["core_hooks"]["base"].items():
        add(f"core_base:{v}", k)
    for k, v in fj["build"]["core_hooks"]["ptp"].items():
        add(f"core_ptp:{v[0]}", k)
    add("core_rtos_printf", fj["build"]["core_hooks"]["rtos"][0])
    for a in fj["card_boot_hooks"]:
        add("card_boot", a)
    for k in ("format_site", "format_mbr_site", "mkdir", "rmdir", "setattr"):
        add(f"card_fmt:{k}", fj["card_format"][k])
    for k in ("write_schema_site", "read_schema_site", "write_block_site", "read_block_site", "erase_block_site"):
        add(f"nvm:{k}", fj["nvm_guard"][k])
    for a in fj["font_sites"]["enter"]:
        add("font_enter", a)
    for a in fj["nor_access"]["requests"]:
        add("nor_req", a)
    add("nor_create", fj["nor_access"]["create_call"])
    for k in ("getter", "getter2", "getter2_check", "getter2_rom", "copy_submit"):
        add(f"nor_res:{k}", fj["nor_resource"][k])
    for lo, hi in fj["nor_cpu"].get("extra_protected", []):
        sites.append(("extra_prot", int(lo, 16), int(hi, 16)))
    return sites


def fmt_c_bytes(data: bytes, indent: str = "    ") -> str:
    lines = []
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in data[i : i + 16])
        lines.append(f"{indent}{chunk},")
    return "\n".join(lines)


def main() -> int:
    assert STOCK_EG.is_file(), f"missing stock EG: {STOCK_EG}"
    eg = STOCK_EG.read_bytes()
    assert len(eg) == 79_144_343

    with tempfile.TemporaryDirectory() as td:
        tdir = Path(td)
        obj = tdir / "cave.o"
        elf = tdir / "cave.elf"
        raw = tdir / "cave.bin"
        subprocess.run(
            ["clang", "--target=aarch64-none-elf", "-march=armv8-a", "-c", str(CAVE_S), "-o", str(obj)],
            check=True,
        )
        subprocess.run(
            ["ld.lld", "-nostdlib", f"-Ttext={CAVE_VA:#x}", str(obj), "-o", str(elf)],
            check=True,
        )
        subprocess.run(["llvm-objcopy", "-O", "binary", "-j", ".text", str(elf), str(raw)], check=True)
        nm_out = subprocess.check_output(["llvm-nm", "-n", str(elf)], text=True)
        dis_out = subprocess.check_output(["llvm-objdump", "-d", str(elf)], text=True)

        cave_bin = raw.read_bytes()
        assert 0 < len(cave_bin) <= 0x800, f"cave too big: {len(cave_bin)}"

        # Reject any FP/SIMD or LL/SC in trampoline cave
        for line in dis_out.splitlines():
            if re.search(r"\b(fadd|fsub|fmul|fdiv|fmov|fcvt|scvtf|ucvtf|ldxr|stxr|ldaxr|stlxr|ldr\s+[qdsv]\d+|str\s+[qdsv]\d+)\b", line):
                raise RuntimeError(f"Disallowed insn in cave.S: {line}")

        syms = {}
        for line in nm_out.splitlines():
            parts = line.split()
            if len(parts) >= 3:
                syms[parts[2]] = int(parts[0], 16)

        prot = load_fenestra_protected()

        spans = []

        def add_span(name: str, va: int, orig_word: int, repl_word: int):
            assert va >= 0x40200000, f"{name}: va {va:#x} < 0x40200000"
            for lbl, lo, hi in prot:
                assert not (va < hi and va + 4 > lo), f"CONFLICT {name}@{va:#x} with {lbl}@{lo:#x}..{hi:#x}"
            off = va - CODE_BASE
            got_word = struct.unpack_from("<I", eg, off)[0]
            assert got_word == orig_word, f"Stock mismatch {name}@{va:#x}: got {got_word:#010x} exp {orig_word:#010x}"
            orig_b = struct.pack("<I", orig_word)
            repl_b = struct.pack("<I", repl_word)
            spans.append((name, va, repl_word, hashlib.sha256(orig_b).digest(), hashlib.sha256(repl_b).digest()))

        # Core 3 hooks
        add_span("hook_151",  0x40CA39BC, encode_branch_u32(0x40CA39BC, 0x40C0DE2C, True),  encode_branch_u32(0x40CA39BC, syms["zf_tramp_151"], True))
        add_span("hook_jpeg", 0x40C9CD64, encode_branch_u32(0x40C9CD64, 0x40C0D300, True),  encode_branch_u32(0x40C9CD64, syms["zf_tramp_jpeg"], True))
        add_span("hook_mcu",  0x40D2A7DC, 0xA9BF7BF3,                                       encode_branch_u32(0x40D2A7DC, syms["zf_tramp_mcu"], False))

        # 2 callers of 0x40338ee8 (NEVER touches Fenestra's protected 0x40338ee8!)
        for idx, cva in enumerate((0x40336394, 0x403364E4)):
            add_span(f"str_caller_{idx}", cva, encode_branch_u32(cva, 0x40338EE8, True), encode_branch_u32(cva, syms["zf_tramp_str"], True))

        # 23 MIPU / Z52 hook sites
        for slot, name, sva, orig_t, is_link in HOOK_SITES:
            add_span(
                f"slot_{slot}_{name}",
                sva,
                encode_branch_u32(sva, orig_t, is_link),
                encode_branch_u32(sva, syms[f"zf_tramp_mipu_{slot}"], is_link),
            )

        # 8 string style clamps
        for idx, (cva, old_w, new_w) in enumerate(STR_STYLE_CLAMPS):
            add_span(f"str_clamp_{idx}", cva, old_w, new_w)

        assert len(spans) == 36, f"expected 36 spans, got {len(spans)}"

        # Verify no duplicate VAs
        vas = [s[1] for s in spans]
        assert len(vas) == len(set(vas)), "duplicate VA in spans!"

        out_lines = [
            "/* Auto-generated by tools/gen_cave_and_patches.py — firmware-free patch descriptors. */",
            "#ifndef ZF_LUT_PATCH_TABLE_H",
            "#define ZF_LUT_PATCH_TABLE_H",
            "#include <stdint.h>",
            "",
            f"#define ZF_LUT_CAVE_VA       UINT64_C(0x{CAVE_VA:08x})",
            f"#define ZF_LUT_TABLE_VA      UINT64_C(0x{TABLE_VA:08x})",
            f"#define ZF_LUT_SPAN_COUNT    {len(spans)}u",
            f"#define ZF_LUT_CAVE_BYTES    {len(cave_bin)}u",
            "",
            "typedef struct {",
            "    uint64_t va;",
            "    uint32_t repl_word;",
            "    uint8_t  orig_sha256[32];",
            "    uint8_t  repl_sha256[32];",
            "} ZfLutPatchSpan;",
            "",
            "static const uint8_t k_zf_lut_cave_bin[ZF_LUT_CAVE_BYTES] = {",
            fmt_c_bytes(cave_bin),
            "};",
            "",
            "static const ZfLutPatchSpan k_zf_lut_spans[ZF_LUT_SPAN_COUNT] = {",
        ]
        for name, va, repl_w, osha, rsha in spans:
            os_hex = ", ".join(f"0x{b:02x}" for b in osha)
            rs_hex = ", ".join(f"0x{b:02x}" for b in rsha)
            out_lines.append(f"    /* {name} */")
            out_lines.append(f"    {{ UINT64_C(0x{va:08x}), 0x{repl_w:08x}u,")
            out_lines.append(f"      {{ {os_hex} }},")
            out_lines.append(f"      {{ {rs_hex} }} }},")
        out_lines.append("};")
        out_lines.append("#endif")
        out_lines.append("")
        OUT_H.write_text("\n".join(out_lines), encoding="utf-8")

        print(f"CAVE_OK bytes={len(cave_bin)} (<= 2048), spans={len(spans)}, fp_simd_llsc=0, conflicts=0")
        print(f"WROTE {OUT_H}")
        # Save disasm for inspection
        (MOD_ROOT / "src" / "_cave_disasm.txt").write_text(dis_out, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
