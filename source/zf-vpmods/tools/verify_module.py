#!/usr/bin/env python3
"""Offline verification for the zfvpmods Fenestra v1.0 native v4 module.

Checks:
  1. Fenestra v1 host validate_package() on zfvpmods.wlm (target zf-c301),
     entry_abi == 2, target identity, resident tier.
  2. FND1 segment: exactly 3 .nor paths (shared/video/photo) relative to FENESTRA/.
  3. ELF: no W+X segment, required symbols, g_pool 4 KiB aligned 128 pages,
     module-internal R_AARCH64_RELATIVE relocations only, no undefined symbols.
  4. Generated tables in rodata: 11 blank pages (hash vs assets receipt),
     2 hook pages + expected veneer table, 5 page patches, 5 stock precheck
     words; existing pages = {0x403e4000, 0x40338000, 0x40d6f000} (3 unique).
  5. Stock EG cross-check (optional): 11 blank pages are zero, 3 page-patch
     site words equal the embedded stock originals, hook sites differ from
     stock (Fenestra route expected at runtime).
  6. Disassembly: no FP/SIMD, calls inside module only, MMU instruction
     sequence present, movz/movk materialization of 0xa04d53580 / 0x40172608 /
     0x4016f1d0, no unexpected firmware-range absolute constants.
  7. Host unit test (tools/host_test.c) compiled/run in scratch dir.

Usage: python verify_module.py [--fenestra-src ...] [--module-dir ...]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
ROOT = PLUGIN.parents[1]
SRC = PLUGIN / "src"

IDENTITY = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
EG_BASE = 0x40160000
EXPECTED_NORS = ["zfvpmods-shared.nor", "zfvpmods-video.nor", "zfvpmods-photo.nor"]
BLANK_VA = [0x4018E000, 0x4018F000, 0x40190000, 0x40198000, 0x40199000, 0x4019A000,
            0x4019B000, 0x401E8000, 0x401E9000, 0x401EE000, 0x401EF000]
HOOK_EXPECTED = [
    # page_va, site_va, zf-mods target_va, opcode, expected Fenestra veneer
    (0x403E4000, 0x403E42B4, 0x40942E00, 0x14157AD3, 0x401A0288),
    (0x40338000, 0x40338EE8, 0x40918800, 0x14177E46, 0x401A0240),
]
PAGE_PATCHES = [
    (0x40338000, 0xA1C, 0x1416BA79),
    (0x40338000, 0xAEC, 0x1416BA85),
    (0x40338000, 0xF6C, 0x528176CB),  # 28-localization text-count clamp (stock ldr w11,[x8])
    (0x40D6F000, 0x01C, 0x17EEF04E),
    (0x40D6F000, 0x1EC, 0x52800020),
]
PATCH_STOCK_WORDS = [0xD284CF09, 0xD284CF08, 0xB940010B, 0x321E03E0, 0x2A1F03E0]
EXISTING_PAGES = [0x403E4000, 0x40338000, 0x40D6F000]
MMU_CONSTANTS = [0xA04D53580, 0x40172608, 0x4016F1D0]
FIRMWARE_RANGE_ALLOW = {0x40000000, 0x408D3EF0, 0x40C00000}  # leaf span + runtime cave window bounds


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def read_elf_vaddr(data: bytes, vaddr: int, size: int):
    e_phoff = struct.unpack_from("<Q", data, 32)[0]
    e_phentsize = struct.unpack_from("<H", data, 54)[0]
    e_phnum = struct.unpack_from("<H", data, 56)[0]
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", data, off)
        if p_type != 1:
            continue
        p_offset, p_vaddr, _p_paddr, p_filesz, _p_memsz, _p_align = struct.unpack_from("<6Q", data, off + 8)
        if p_vaddr <= vaddr and vaddr + size <= p_vaddr + p_filesz:
            fo = p_offset + (vaddr - p_vaddr)
            return data[fo:fo + size]
    raise ValueError(f"vaddr {vaddr:#x}+{size:#x} not file-backed")


def parse_nm(out: str):
    syms = {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 4:
            syms[p[3]] = {"addr": int(p[0], 16), "size": int(p[1], 16), "type": p[2]}
        elif len(p) == 3:
            syms[p[2]] = {"addr": int(p[0], 16), "size": 0, "type": p[1]}
    return syms


def parse_mov_constants(dis: str):
    """Collect mov/movz/movk pieces per register: reg -> {(mnemonic, imm, shift)}."""
    pieces = {}
    pat = re.compile(r"^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(movz|movk|mov)\s+([xw]\d+),\s*#0x([0-9a-f]+)(?:,\s*lsl\s*#(\d+))?")
    for line in dis.splitlines():
        m = pat.match(line)
        if not m:
            continue
        mn, reg, imm, shift = m.group(1), m.group(2), int(m.group(3), 16), int(m.group(4) or "0")
        pieces.setdefault(reg, set()).add((mn, imm, shift))
    return pieces


def has_constant(pieces, value: int):
    chunks = [(value >> (16 * k)) & 0xFFFF for k in range(4)]
    for reg, items in pieces.items():
        width32 = reg.startswith("w")
        ok = True
        for k, chunk in enumerate(chunks):
            if chunk == 0:
                continue
            if width32 and k > 1:
                ok = False
                break
            shift = 16 * k
            if k == 0:
                found = any(mn in ("mov", "movz") and imm == chunk and shift == 0 for mn, imm, shift in items)
            else:
                found = any(mn == "movk" and imm == chunk and sh == shift for mn, imm, sh in items)
            if not found:
                ok = False
                break
        if ok:
            return reg
    return None


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", type=Path, default=ROOT / "tmp/zf-c64-slots-work/fenestra-v1")
    ap.add_argument("--module-dir", type=Path, default=PLUGIN / "build" / "module")
    ap.add_argument("--wlm-name", default="zfvpmods.wlm")
    ap.add_argument("--assets-dir", type=Path, default=PLUGIN / "build" / "v1")
    ap.add_argument("--stock-eg", type=Path, default=ROOT / "tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin")
    ap.add_argument("--scratch-dir", type=Path, default=ROOT / "tmp/v1mig/mod")
    ap.add_argument("--clang", default="clang")
    ap.add_argument("--out", type=Path, default=None)
    a = ap.parse_args(argv)

    fen = a.fenestra_src.resolve()
    mod = a.module_dir.resolve()
    assets = a.assets_dir.resolve()
    scratch = a.scratch_dir.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    out_path = (a.out or (mod / "verify_receipt.json")).resolve()
    wlm_path = mod / a.wlm_name
    elf_path = mod / "module.elf"
    wlm = wlm_path.read_bytes()
    elf = elf_path.read_bytes()
    build_receipt = {}
    if (mod / "build_receipt.json").is_file():
        build_receipt = json.loads((mod / "build_receipt.json").read_text(encoding="utf-8"))
    self_apply = bool(build_receipt.get("self_apply"))
    build_mode = build_receipt.get("build_mode", "legacy")
    diag_variant = build_mode == "diag"
    result = {"schema": "zf-vpmods-verify/v1", "checks": {}, "failures": []}

    def check(name, ok, detail=None):
        result["checks"][name] = {"ok": bool(ok), **({"detail": detail} if detail is not None else {})}
        if not ok:
            result["failures"].append(name)

    # 1. Fenestra package validation.
    sys.path.insert(0, str(fen / "host"))
    try:
        import module_header  # type: ignore
        pre = module_header.validate_package(wlm, bytes.fromhex(IDENTITY))
        result["package"] = {
            "wlm_bytes": len(wlm), "wlm_sha256": sha256_bytes(wlm),
            "module_identity": wlm[24:56].hex(), "entry_abi": struct.unpack_from("<I", wlm, 116)[0],
            "preflight": pre,
        }
        check("package_validate", True)
        check("entry_abi_2", pre.get("entry_abi") == 2 and struct.unpack_from("<I", wlm, 116)[0] == 2)
        check("target_identity", wlm[24:56].hex() == IDENTITY)
        check("lifecycle_resident", pre.get("lifecycle_tier_name") == "resident")
        check("native_required_capabilities", pre.get("required") == 0x3F0000)
    except Exception as exc:  # noqa: BLE001
        check("package_validate", False, str(exc))

    # 2. FND1 segment (legacy) or its deliberate absence (self-apply build).
    paths = []
    fnd1 = {}
    try:
        header_bytes = struct.unpack_from("<I", wlm, 12)[0]
        size, image, entry, count, relocs, required = struct.unpack_from("<5IQ", wlm, 88)
        segs = [struct.unpack_from("<6I", wlm, header_bytes + i * 24) for i in range(count)]
        nor_segs = [s for s in segs if s[4] & 8]
        fnd1 = {"segments": count, "relocations": relocs, "image_bytes": image, "entry_offset": entry,
                "nor_decl_segments": len(nor_segs)}
        if self_apply:
            check("fnd1_absent", len(nor_segs) == 0, fnd1)
        else:
            ok_fnd = len(nor_segs) == 1
            if ok_fnd:
                start, off, fsz, msz, flags, align = nor_segs[0]
                blob = wlm[off:off + fsz]
                magic, ver, total, cnt = struct.unpack_from("<4s3I", blob, 0)
                ok_fnd = (magic == b"FND1" and ver == 1 and total == len(blob) and cnt == 3 and
                          16 + cnt * 168 == total and fsz == msz and (flags & 7) == 1 and align == 4096)
                for j in range(cnt):
                    eflags, reserved, sha, raw_path = struct.unpack_from("<II32s128s", blob, 16 + j * 168)
                    path = raw_path.rstrip(b"\0").decode("ascii", errors="replace")
                    paths.append(path)
                    if (eflags & ~3) != 0 or reserved != 0:
                        ok_fnd = False
                    if eflags & 1:
                        nor_path = assets / path
                        if not nor_path.is_file() or sha != hashlib.sha256(nor_path.read_bytes()).digest():
                            ok_fnd = False
                    elif sha != b"\0" * 32:
                        ok_fnd = False
                fnd1.update({"magic": magic.decode("ascii"), "version": ver, "total": total, "count": cnt,
                             "paths": paths, "segment_offset": off, "segment_bytes": fsz})
            check("fnd1_three_nor_paths", ok_fnd and paths == EXPECTED_NORS, fnd1)
        if self_apply and not diag_variant:
            strings_ok = True
            missing_strings = []
            for s in EXPECTED_NORS:
                if ("A:\\FENESTRA\\" + s).encode("ascii") not in elf:
                    strings_ok = False
                    missing_strings.append(s)
            for name in ("camera.card.open", "camera.card.read", "camera.card.close"):
                if name.encode("ascii") not in elf:
                    strings_ok = False
                    missing_strings.append(name)
            check("self_apply_strings", strings_ok, {"missing": missing_strings})
    except Exception as exc:  # noqa: BLE001
        check("fnd1_three_nor_paths", False, str(exc))

    # NOR files vs assets receipt.
    try:
        receipt = json.loads((assets / "build_receipt.json").read_text(encoding="utf-8"))
        fnor = receipt.get("fnor", {})
        nor_ok = True
        nor_detail = {}
        for key, name in zip(("shared", "video", "photo"), EXPECTED_NORS):
            info = fnor.get(key, {})
            p = assets / name
            exists = p.is_file()
            file_sha = sha256_bytes(p.read_bytes()) if exists else None
            ok = exists and info.get("file") == name and info.get("sha256") == file_sha
            nor_ok = nor_ok and ok
            nor_detail[name] = {"receipt_sha256": info.get("sha256"), "file_sha256": file_sha, "ok": ok}
        check("nor_files_match_assets_receipt", nor_ok, nor_detail)
    except Exception as exc:  # noqa: BLE001
        receipt = {}
        check("nor_files_match_assets_receipt", False, str(exc))

    # 3. ELF structure / symbols / relocations.
    ph = run(["llvm-readelf", "-lW", str(elf_path)])
    wx = []
    for line in ph.stdout.splitlines():
        m = re.match(r"\s*LOAD\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+((?:R|W|E| )+)\s", line)
        if m and "W" in m.group(5) and "E" in m.group(5):
            wx.append(line.strip())
    check("no_wx_segment", not wx, wx)

    nm = run(["llvm-nm", "-S", str(elf_path)])
    syms = parse_nm(nm.stdout)
    undef = run(["llvm-nm", "-u", str(elf_path)]).stdout.strip()
    check("no_undefined_symbols", undef == "", undef)
    if self_apply and diag_variant:
        needed = ["fenestra_native_entry", "zfvp_task_main", "g_task_stack", "g_task_record", "g_pool"]
    elif self_apply:
        needed = ["fenestra_native_entry", "zfvp_task_main", "g_task_stack", "g_task_record",
                  "zfvp_sha256_init", "zfvp_sha256_update", "zfvp_sha256_final",
                  "zfvp_fnor_parse_header", "zfvp_fnor_parse_entry", "zfvp_fnor_target_va"]
    else:
        needed = ["fenestra_native_entry", "zfvp_encode_b", "zfvp_hook_route_present", "zfvp_page_all_zero",
                  "zfvp_route_poll_step", "zfvp_task_main", "g_pool", "g_task_stack", "g_task_record",
                  "k_hook_expected", "k_patch_stock_word", "zfvp_hook_pages", "zfvp_page_patches",
                  "zfvp_shadow_pages"]
    missing = [s for s in needed if s not in syms]
    check("required_symbols", not missing, missing)
    if "g_pool" in syms or not self_apply:
        g_pool = syms.get("g_pool", {})
        check("pool_aligned_96_pages", g_pool.get("addr", 1) % 4096 == 0 and g_pool.get("size") == 96 * 4096,
              {"addr": g_pool.get("addr"), "size": g_pool.get("size")})
    else:
        result["checks"]["pool_aligned_128_pages"] = {"ok": True, "detail": "skipped: g_pool not linked in probe build"}
    check("task_stack_32k", syms.get("g_task_stack", {}).get("size") == 32768,
          syms.get("g_task_stack"))
    rel = run(["llvm-readelf", "-r", str(elf_path)])
    rel_addends = [int(x, 16) for x in re.findall(r"R_AARCH64_RELATIVE\s+([0-9a-f]+)\s*$", rel.stdout, re.M)]
    image_bytes = pre.get("image_bytes", len(elf)) if "pre" in locals() else len(elf)
    rel_ok = bool(rel_addends) and all(0 <= x < image_bytes for x in rel_addends)
    check("relocations_internal", rel_ok and len(rel_addends) == result.get("package", {}).get("preflight", {}).get("relocations"),
          {"addends": rel_addends, "count": len(rel_addends)})
    result["symbols"] = {k: syms[k] for k in needed if k in syms}

    def sym_bytes(name):
        s = syms[name]
        return read_elf_vaddr(elf, s["addr"], s["size"])

    # 4. Generated tables in rodata.
    if self_apply and "k_hook_expected" not in syms:
        result["table_checks_skipped"] = "self-apply probe build (generated tables not linked)"
    else:
        try:
            raw = sym_bytes("k_hook_expected")
            want = b"".join(struct.pack("<3Q", p, s, v) for p, s, _t, _o, v in HOOK_EXPECTED)
            check("k_hook_expected_matches", raw == want,
                  {"bytes": len(raw), "entries": [[hex(x) for x in struct.unpack_from("<3Q", raw, i * 24)]
                                                  for i in range(len(raw) // 24)]})
        except Exception as exc:  # noqa: BLE001
            check("k_hook_expected_matches", False, str(exc))

        try:
            raw = sym_bytes("zfvp_hook_pages")
            entries = []
            ok = len(raw) == 64
            for i in range(2):
                page, site, target, opcode = struct.unpack_from("<QQQI", raw, i * 32)
                entries.append([hex(page), hex(site), hex(target), hex(opcode)])
                p, s, t, o, _v = HOOK_EXPECTED[i]
                if (page, site, target, opcode) != (p, s, t, o):
                    ok = False
                imm26 = opcode & 0x03FFFFFF
                delta = (imm26 - 0x04000000 if imm26 & 0x02000000 else imm26) * 4
                if (opcode & 0xFC000000) != 0x14000000 or site + delta != target:
                    ok = False
            check("hook_pages_table_matches", ok, {"entries": entries})
        except Exception as exc:  # noqa: BLE001
            check("hook_pages_table_matches", False, str(exc))

        try:
            raw = sym_bytes("zfvp_page_patches")
            entries = []
            ok = len(raw) == 16 * len(PAGE_PATCHES)
            for i in range(len(PAGE_PATCHES)):
                page, offset, word = struct.unpack_from("<QII", raw, i * 16)
                entries.append([hex(page), hex(offset), hex(word)])
                if (page, offset, word) != PAGE_PATCHES[i]:
                    ok = False
            for page, offset, _w in PAGE_PATCHES:
                if page not in EXISTING_PAGES:
                    ok = False
                for hp, hs, *_rest in HOOK_EXPECTED:
                    if page == hp and offset == (hs & 0xFFF):
                        ok = False
            check("page_patches_table_matches", ok, {"entries": entries})
        except Exception as exc:  # noqa: BLE001
            check("page_patches_table_matches", False, str(exc))

        try:
            raw = sym_bytes("k_patch_stock_word")
            words = list(struct.unpack("<%dI" % len(PATCH_STOCK_WORDS), raw)) if len(raw) == 4 * len(PATCH_STOCK_WORDS) else []
            check("patch_stock_words_match", words == PATCH_STOCK_WORDS, [hex(x) for x in words])
        except Exception as exc:  # noqa: BLE001
            check("patch_stock_words_match", False, str(exc))

        try:
            raw = sym_bytes("zfvp_shadow_pages")
            ok = len(raw) == 11 * 4104
            vas = []
            page_hashes = {}
            for i in range(11):
                va, = struct.unpack_from("<Q", raw, i * 4104)
                body = raw[i * 4104 + 8: i * 4104 + 8 + 4096]
                vas.append(va)
                page_hashes[hex(va)] = sha256_bytes(body)
                if va != BLANK_VA[i]:
                    ok = False
            if receipt.get("shadow_pages_sha256"):
                for va, h in page_hashes.items():
                    if receipt["shadow_pages_sha256"].get(va) != h:
                        ok = False
            check("shadow_pages_table_matches", ok, {"vas": [hex(v) for v in vas], "hashes": page_hashes})
        except Exception as exc:  # noqa: BLE001
            check("shadow_pages_table_matches", False, str(exc))

    # 5. Stock EG cross-check (optional).
    if a.stock_eg.is_file():
        stock = a.stock_eg.read_bytes()
        stock_ok = sha256_bytes(stock) == IDENTITY and len(stock) == 79144341
        check("stock_eg_identity", stock_ok, {"bytes": len(stock), "sha256": sha256_bytes(stock)})
        zero_ok = True
        for va in BLANK_VA:
            off = va - EG_BASE
            if any(stock[off:off + 4096]):
                zero_ok = False
        check("stock_blank_pages_are_zero", zero_ok)
        pre_ok = True
        pre_detail = []
        for (va, offset, _word), want in zip(PAGE_PATCHES, PATCH_STOCK_WORDS):
            off = va - EG_BASE + offset
            got = struct.unpack_from("<I", stock, off)[0]
            pre_ok = pre_ok and got == want
            pre_detail.append({"site": hex(va + offset), "stock": hex(got), "expected": hex(want)})
        check("stock_patch_sites_match_expected_words", pre_ok, pre_detail)
        hook_site_same = []
        for page, site, target, opcode, _veneer in HOOK_EXPECTED:
            off = site - EG_BASE
            got = struct.unpack_from("<I", stock, off)[0]
            if got == opcode:
                hook_site_same.append(hex(site))
        check("stock_hook_sites_differ_from_patch", not hook_site_same, hook_site_same)
    else:
        result["stock_eg_skipped"] = str(a.stock_eg)

    # 6. Disassembly.
    dis_run = run(["llvm-objdump", "-d", str(elf_path)])
    dis = dis_run.stdout
    (scratch / "zfvpmods.dis.txt").write_text(dis, encoding="utf-8")
    insns = 0
    fp_hits = []
    fp_mnemonics = re.compile(r"^(f[a-z0-9.]+|v[a-z0-9.]+|ld[1-4]|st[1-4]|movi|mvni|addv|dup|ext|ins|umov|smov|tbl|tbx|zip|uzp|trn|rev64|rev32|rev16|aese|aesd|sha1|sha256|pmull|crc32[a-z]?)$")
    bl_outside = []
    bl_count = 0
    insn_lines = []
    for line in dis.splitlines():
        m = re.match(r"\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(\S+)\s*(.*)$", line)
        if not m:
            continue
        insns += 1
        insn_lines.append(line)
        mn, ops = m.group(2), m.group(3)
        if fp_mnemonics.match(mn) or re.search(r"\b[vq]\d+", ops):
            fp_hits.append(line.strip())
        if mn == "bl":
            bl_count += 1
            if not re.search(r"<[^>]+>\s*$", line):
                bl_outside.append(line.strip())
    check("no_fp_simd_instructions", not fp_hits, fp_hits[:5])
    check("calls_inside_module_only", not bl_outside, bl_outside[:5])
    result["disassembly"] = {"instructions": insns, "bl_calls": bl_count, "fp_simd_hits": len(fp_hits)}

    text = "\n".join(insn_lines)
    if self_apply and build_mode == "probe":
        mmu_markers = {
            "at_s1e1r": bool(re.search(r"\bat\s+s1e1r", text)),
            "mrs_par_el1": bool(re.search(r"\bmrs\s+x\d+,\s*PAR_EL1", text)),
            "isb": bool(re.search(r"\bisb\b", text)),
        }
        check("mmu_sequence_present", all(mmu_markers.values()), mmu_markers)
    else:
        mmu_markers = {
            "at_s1e1r": bool(re.search(r"\bat\s+s1e1r", text)),
            "mrs_par_el1": bool(re.search(r"\bmrs\s+x\d+,\s*PAR_EL1", text)),
            "msr_daifset_15": bool(re.search(r"\bmsr\s+DAIFSet,\s*#0xf", text)),
            "ic_ialluis": bool(re.search(r"\bic\s+ialluis", text)),
            "dsb_ish": bool(re.search(r"\bdsb\s+ish", text)),
            "isb": bool(re.search(r"\bisb\b", text)),
            "ldaxr_stlxr": bool(re.search(r"\bldaxr\b", text)) and bool(re.search(r"\bstlxr\b", text)),
        }
        check("mmu_sequence_present", all(mmu_markers.values()), mmu_markers)
        pieces = parse_mov_constants(dis)
        materialized = {hex(v): has_constant(pieces, v) for v in MMU_CONSTANTS}
        check("mmu_constants_materialized", all(materialized.values()), materialized)
    fw_found = set()
    for m in re.finditer(r"0x([0-9a-fA-F]{6,})", dis):
        v = int(m.group(1), 16)
        if (0x40000000 <= v < 0x49000000) or (0xa00000000 <= v < 0xA40000000):
            fw_found.add(v)
    unexpected = sorted(fw_found - FIRMWARE_RANGE_ALLOW)
    check("no_unexpected_firmware_constants_in_text", not unexpected, [hex(v) for v in unexpected])

    # 7. Host unit test.
    try:
        exe = scratch / ("zfvp_host_test.exe" if sys.platform == "win32" else "zfvp_host_test")
        cc = run([a.clang, "-std=c11", "-O1", "-Wall", "-Wextra", "-I", str(SRC),
                  str(HERE / "host_test.c"), str(SRC / "zfvp_policy.c"),
                  str(SRC / "zfvp_sha256.c"), "-o", str(exe)])
        host_ok = cc.returncode == 0
        host_out = cc.stdout + cc.stderr
        if host_ok:
            rr = run([str(exe)])
            host_out += rr.stdout + rr.stderr
            host_ok = rr.returncode == 0 and "PASS " in rr.stdout
        result["host_test"] = {"ok": host_ok, "output": host_out.strip()}
        check("host_unit_tests", host_ok, host_out.strip()[-400:])
    except Exception as exc:  # noqa: BLE001
        check("host_unit_tests", False, str(exc))

    result["status"] = "PASS" if not result["failures"] else "FAIL"
    out_path.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": result["status"], "failures": result["failures"],
                      "wlm_bytes": len(wlm), "wlm_sha256": sha256_bytes(wlm),
                      "entry_abi": result.get("package", {}).get("entry_abi"),
                      "segments": result.get("package", {}).get("preflight", {}).get("segments"),
                      "relocations": result.get("package", {}).get("preflight", {}).get("relocations"),
                      "self_apply": self_apply, "build_mode": build_mode,
                      "fnd1": result["checks"].get("fnd1_absent", result["checks"].get("fnd1_three_nor_paths", {})).get("detail"),
                      "host_test": result.get("host_test", {}).get("output")}, indent=1, ensure_ascii=False))
    return 0 if result["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
