#!/usr/bin/env python3
"""Offline verification for the zf-more-ctrl diag1 Fenestra v1.0 native v4 module."""
from __future__ import annotations
import argparse, hashlib, json, re, struct, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
ROOT = PLUGIN.parents[1]
IDENTITY = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
MODULE_ID = "zf-more-ctrl"
ROUTE_PAGES = (0x40338000, 0x403E4000)
CAVE_LO = 0x408D3EF0; CAVE_HI = 0x40C00000

def sha256_bytes(b): return hashlib.sha256(b).hexdigest()
def run(cmd): return subprocess.run(cmd, capture_output=True, text=True)

def elf_load_segments(elf):
    if elf[:4] != b"\x7fELF" or elf[4] != 2 or elf[5] != 1:
        raise ValueError("not ELF64 little-endian")
    e_phoff = struct.unpack_from("<Q", elf, 0x20)[0]
    e_phentsize = struct.unpack_from("<H", elf, 0x36)[0]
    e_phnum = struct.unpack_from("<H", elf, 0x38)[0]
    loads = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type = struct.unpack_from("<I", elf, off)[0]
        p_offset, p_vaddr, _paddr, p_filesz, _memsz = struct.unpack_from("<QQQQQ", elf, off + 8)
        if p_type == 1:
            loads.append((p_vaddr, p_offset, p_filesz))
    return loads

def read_elf_va(elf, loads, va, size):
    for vaddr, off, filesz in loads:
        if vaddr <= va and va + size <= vaddr + filesz:
            start = off + (va - vaddr)
            return elf[start:start + size]
    raise ValueError(f"VA not in LOAD segment: {hex(va)}+{size}")

def expected_record_flags(rec):
    va = int(rec["va"]); ln = int(rec["len"]); orig = bytes.fromhex(rec["orig"])
    flags = 0
    if (va & ~0xFFF) in ROUTE_PAGES: flags |= 1
    if CAVE_LO <= va and va + ln <= CAVE_HI and orig == bytes(ln): flags |= 2
    if va >= 0xA00000000: flags |= 4
    return flags

def parse_nm(out):
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4:
            addr, size, kind, name = parts
            syms[name] = {"addr": int(addr, 16), "size": int(size, 16), "kind": kind}
        elif len(parts) == 3:
            addr, kind, name = parts
            syms[name] = {"addr": int(addr, 16), "size": 0, "kind": kind}
    return syms

def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--fenestra-src", type=Path, default=Path("fenestra-v1"),
                    help="Fenestra v1.0 source tree")
    ap.add_argument("--module-dir", type=Path, default=PLUGIN / "build" / "zf-more-ctrl")
    ap.add_argument("--records", type=Path, default=PLUGIN / "evidence" / "records_minus42_full.json")
    ap.add_argument("--out", type=Path, default=None)
    a = ap.parse_args(argv)
    fen = a.fenestra_src.resolve(); mod = a.module_dir.resolve()
    out_path = (a.out or (mod / "verify_receipt.json")).resolve()
    wlm_path = mod / f"{MODULE_ID}.wlm"; elf_path = mod / "module.elf"
    wlm = wlm_path.read_bytes(); elf = elf_path.read_bytes()
    recs = json.load(open(a.records, encoding="utf-8"))
    result = {"schema": "zf-more-ctrl-verify/v1", "checks": {}, "failures": []}
    def check(name, ok, detail=None):
        result["checks"][name] = {"ok": bool(ok), **({"detail": detail} if detail is not None else {})}
        if not ok: result["failures"].append(name)

    # 1. Fenestra package validation
    sys.path.insert(0, str(fen / "host"))
    try:
        import module_header  # type: ignore
        pre = module_header.validate_package(wlm, bytes.fromhex(IDENTITY))
        result["package"] = {"wlm_bytes": len(wlm), "wlm_sha256": sha256_bytes(wlm),
                             "entry_abi": struct.unpack_from("<I", wlm, 116)[0], "preflight": pre}
        check("package_validate", True)
        check("entry_abi_2", pre.get("entry_abi") == 2 and struct.unpack_from("<I", wlm, 116)[0] == 2)
        check("target_identity", wlm[24:56].hex() == IDENTITY)
        check("lifecycle_resident", pre.get("lifecycle_tier_name") == "resident")
        check("native_required_capabilities", pre.get("required") == 0x3F0000, pre.get("required"))
    except Exception as exc:
        check("package_validate", False, str(exc))

    # 2. ELF structure
    ph = run(["llvm-readelf", "-lW", str(elf_path)])
    wx = []
    for line in ph.stdout.splitlines():
        m = re.match(r"\s*LOAD\s+0x[0-9a-f]+\s+0x[0-9a-f]+\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+((?:R|W|E| )+)\s", line)
        if m and "W" in m.group(3) and "E" in m.group(3): wx.append(line.strip())
    check("no_wx_segment", not wx, wx)
    nm = run(["llvm-nm", "-S", str(elf_path)])
    syms = parse_nm(nm.stdout)
    undef = run(["llvm-nm", "-u", str(elf_path)]).stdout.strip()
    check("no_undefined_symbols", undef == "", undef)
    for s in ("fenestra_native_entry", "zfmc_task_main", "g_pool", "g_task_stack", "g_task_record", "zfmc_records",
              "zfmc_orig", "zfmc_patch", "zfmc_task_main", "page_replace"):
        check("symbol_" + s, s in syms)
    gp = syms.get("g_pool", {})
    check("g_pool_align_4096", gp.get("addr", 1) % 4096 == 0, hex(gp.get("addr", 0)))
    check("g_pool_size_64_pages", gp.get("size") == 64 * 4096, gp.get("size"))
    zr = syms.get("zfmc_records", {})
    check("zfmc_records_size", zr.get("size") == len(recs) * 24, zr.get("size"))

    # 3. Table consistency vs records JSON
    check("record_count", len(recs) == 303, len(recs))
    total = sum(r["len"] for r in recs)
    check("record_bytes", total == 33814, total)
    route = [r for r in recs if (r["va"] & ~0xFFF) in (0x40338000, 0x403E4000)]
    cave = [r for r in recs if CAVE_LO <= r["va"] and r["va"] + r["len"] <= CAVE_HI and bytes.fromhex(r["orig"]) == bytes(r["len"])]
    live = [r for r in recs if r["va"] >= 0xA00000000]
    result["tables"] = {"route_page": len(route), "cave": len(cave), "live": len(live)}
    check("route_page_records_4", len(route) == 4, [hex(r["va"]) for r in route])
    check("live_records_present", len(live) >= 5, len(live))
    check("cave_records_present", len(cave) >= 10, len(cave))

    # 3b. Byte-level table consistency: ELF arrays/table vs records JSON
    try:
        loads = elf_load_segments(elf)
        orig_expected = b"".join(bytes.fromhex(r["orig"]) for r in recs)
        patch_expected = b"".join(bytes.fromhex(r["patched"]) for r in recs)
        orig_sym = syms.get("zfmc_orig", {})
        patch_sym = syms.get("zfmc_patch", {})
        rec_sym = syms.get("zfmc_records", {})
        orig_actual = read_elf_va(elf, loads, orig_sym.get("addr", 0), orig_sym.get("size", 0))
        patch_actual = read_elf_va(elf, loads, patch_sym.get("addr", 0), patch_sym.get("size", 0))
        rec_actual = read_elf_va(elf, loads, rec_sym.get("addr", 0), rec_sym.get("size", 0))
        check("zfmc_orig_bytes_match_records", orig_actual == orig_expected,
              {"elf_size": len(orig_actual), "records_size": len(orig_expected)})
        check("zfmc_patch_bytes_match_records", patch_actual == patch_expected,
              {"elf_size": len(patch_actual), "records_size": len(patch_expected)})
        expected_table = bytearray()
        oo = 0
        po = 0
        for r in recs:
            ln = int(r["len"])
            expected_table.extend(struct.pack("<QIIII", int(r["va"]), ln, oo, po, expected_record_flags(r)))
            oo += ln
            po += ln
        if len(rec_actual) != len(expected_table):
            check("zfmc_records_match_records", False,
                  {"elf_size": len(rec_actual), "expected_size": len(expected_table)})
        else:
            mismatches = []
            for idx in range(len(recs)):
                if rec_actual[idx*24:(idx+1)*24] != bytes(expected_table[idx*24:(idx+1)*24]):
                    mismatches.append(idx)
                    if len(mismatches) >= 5:
                        break
            check("zfmc_records_match_records", not mismatches, {"first_mismatches": mismatches})
    except Exception as exc:
        check("zfmc_orig_bytes_match_records", False, str(exc))
        check("zfmc_patch_bytes_match_records", False, str(exc))
        check("zfmc_records_match_records", False, str(exc))

    # 4. Disassembly checks
    dis = run(["llvm-objdump", "-d", str(elf_path)])
    text = dis.stdout
    fp_lines = [l for l in text.splitlines() if re.search(r"\b(fadd|fsub|fmul|fdiv|fmla|fmov|ldr\s+q|str\s+q|fcvt)\b", l)]
    check("no_fp_simd", not fp_lines, fp_lines[:5])
    for key, pat in [("at_s1e1r", r"at\s+s1e1r"), ("at_s1e1w", r"at\s+s1e1w"), ("dc_cvac", r"dc\s+cvac"),
                     ("ic_ialluis", r"ic\s+ialluis"), ("par_el1", r"(?i)par_el1")]:
        check("instr_" + key, re.search(pat, text) is not None)
    # movz/movk materialization constants: parse pairs of 16-bit immediates in movz/movk sequences
    imms = []
    for m in re.finditer(r"mov[kz]?\s+[xw]\d+,\s*#(0x[0-9a-f]+)(?:,\s*lsl\s*#(\d+))?", text):
        val = int(m.group(1), 16); sh = int(m.group(2) or 0)
        imms.append(("", val, sh))
    def has_const(target):
        # naive: look for exact 16-bit limbs in sh-appropriate slots
        limbs = {0: target & 0xFFFF, 16: (target >> 16) & 0xFFFF, 32: (target >> 32) & 0xFFFF, 48: (target >> 48) & 0xFFFF}
        found = {k: False for k in limbs if limbs[k]}
        for _, val, sh in imms:
            if sh in found and val == limbs[sh]: found[sh] = True
        return all(found.values())
    for c in (0xA04D53580, 0x40172608, 0x4016F1D0):
        check("const_%x" % c, has_const(c))
    routes_blob = struct.pack("<6Q", 0x40338000, 0x40338EE8, 0x401A0240, 0x403E4000, 0x403E42B4, 0x401A0288)
    check("route_table_in_rodata", elf.find(routes_blob) >= 0)

    result["status"] = "PASS" if not result["failures"] else "FAIL"
    out_path.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": result["status"], "failures": result["failures"], "tables": result.get("tables"),
                      "wlm_bytes": len(wlm), "wlm_sha256": sha256_bytes(wlm)}))
    return 0 if result["status"] == "PASS" else 1

if __name__ == "__main__":
    raise SystemExit(main())
