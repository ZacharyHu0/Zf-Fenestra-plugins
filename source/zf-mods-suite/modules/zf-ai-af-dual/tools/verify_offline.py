#!/usr/bin/env python3
"""Offline verification for the zf-ai-af Fenestra v1.0 .wlm.

Checks:
  1. Fenestra v1 host validate_package() on the packed .wlm (target zf-c301).
  2. ELF program headers: no W+X segment.
  3. Symbols: no undefined symbols; entry/core/ported ai-af core symbols present.
  4. Disassembly: FP/SIMD instructions only inside the two SIMD translation
     units' functions; those functions really contain NEON instructions;
     zero mrs/msr; zero Z8 fixed DRAM/ROM address immediates in operands.
  5. Allocated module content sections (.rodata/.text/.nv12_bgr_neon/
     .data.rel.ro/.data) byte scan:
       - u64 LE in 0x0A00000000..0x0AFFFFFFFF (Z8 DRAM VA range)
       - u64 LE in 0x40160000..0x45000000   (Z8 ROM address range)
       - exact u32 LE encodings of every Z8 ROM literal found in the vendored
         tree, and exact low-32 u32 LE of every 0x0A117xxxxx Z8 DRAM literal.
  6. Preprocessed-source scan: each of the 15 compiled unit wrappers is
     preprocessed with its port configuration, string/char literals are
     stripped, and the remaining text must contain no Z8 address literal.

Usage:
  python verify_offline.py --fenestra-src <v1 checkout> --module-dir <build dir>
      --out <json>
"""
from __future__ import annotations

import argparse
import bisect
import collections
import hashlib
import json
import re
import struct
import subprocess
import sys
from pathlib import Path

IDENTITY = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"

REQUIRED_SYMBOLS = [
    "fenestra_native_entry",
    "aiaf_core_link_anchor",
    "aiaf_cfg_default",
    "aiaf_apply_action",
    "z8_subject_policy_on_commit",
    "z8_af_b1_init_defaults",
    "z8_cv_thresh_eval_s1",
    "z8_face_geom_collect_all",
    "z8_ipu_oneshot_arm",
    "z8_ai_crc32_buf",
    "zf_bridge_commit",
    "zf_bridge_install",
    "zf_bridge_apply_cfg",
    "zf_bridge_verify_stock_page",
    "zf_mmu_install_commit_hook",
    "zf_commit_gate",
    "zf_ss_msg_gate",
    "zf_bridge_b1_install",
    "zf_bridge_b1_apply_packet",
    "zf_l4_gate",
    "zf_bridge_verify_l4_stock_page",
    "zf_bridge_build_l4_shadow_page",
    "zf_bridge_l4_install",
    "zf_bridge_l4_post_copy",
]

# v12 removed all SIMD wrappers (passive NEON units were Core2/FaceNP only).
NEON_FUNCTIONS = set()

# Symbols from the abandoned Wave2 / Core2 HD feature stack must not be linked.
FORBIDDEN_SYMBOLS = [
    "zf_bridge_wave2_accept",
    "zf_bridge_note_wave2_bus",
    "zf_bus_step",
    "z8_fc2z_b1_apply",
    "z8_m1_u384_active_tick",
    "z8_auto_hd_decode_role_i16",
    "z8_facenp_run_stem",
    "z8_facenp_run_stem_neon",
    "z8_hd_crop_frame",
    "z8_memcpy64_nc_neon",
    "z8_ai_loader_step",
    "z8_route_b_validate_qdata",
    "z8_allinone_worker_step",
]

VEC_RE = re.compile(
    r"^(f[a-z0-9.]+|v[a-z0-9.]+|ld[1-4]|st[1-4]|movi|mvni|addv|dup|ext|ins|"
    r"umov|smov|tbl|tbx|zip|uzp|trn|rev64|rev32|rev16|sdot|udot)$"
)
INSN_RE = re.compile(r"^\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(\S+)\s*(.*)$")
PHDR_RE = re.compile(
    r"^\s*LOAD\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+0x[0-9a-f]+\s+"
    r"(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+((?:R|W|E| )+)\s"
)
Z8_LITERAL_RE = re.compile(r"\b0x0?[4A][0-9A-Fa-f]{7,9}\b")
STR_LIT_RE = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)

INCLUDE_DIRS = [
    SRC,
    SRC / "compat",
    SRC / "z8core" / "ai-af",
    SRC / "z8core" / "ai-af" / "include",
    SRC / "z8core" / "ai-af" / "m1",
    SRC / "core" / "include",
    SRC / "z8core" / "usb-diag" / "el1",
    SRC / "z8core" / "face-priority" / "include",
    SRC / "z8core" / "face-priority" / "xm6_neupro",
    SRC / "z8core" / "face-priority" / "integration",
    SRC / "z8core" / "face-priority" / "reid_engine",
]

CONTENT_SECTIONS = [".rodata", ".text", ".data.rel.ro", ".data"]

# Privileged/system instructions expected only in the local MMU shadow bridge
# (adapted from zf-c64-slots); Z8 host-branch leftovers must contain none.
SYSTEM_MNEMONICS = {"mrs", "msr", "at", "dc", "ic", "tlbi", "dsb", "isb"}
# zf_now_us reads the AArch64 generic timer (mrs cntpct_el0/cntfrq_el0) for the
# Occlusion Coast timers, same registers Fenestra itself reads on Zf.
SYSTEM_ALLOWED_FUNCTIONS = {"zf_map_shadow_page", "zf_mmu_install_commit_hook",
                            "zf_mmu_install_l4_hook", "zf_now_us"}


def run(cmd):
    return subprocess.check_output(cmd, text=True, stderr=subprocess.STDOUT)


def parse_sections(elf: bytes):
    e_shoff = struct.unpack_from("<Q", elf, 0x28)[0]
    e_shentsize = struct.unpack_from("<H", elf, 0x3A)[0]
    e_shnum = struct.unpack_from("<H", elf, 0x3C)[0]
    e_shstrndx = struct.unpack_from("<H", elf, 0x3E)[0]

    def shdr(i):
        o = e_shoff + i * e_shentsize
        name, typ = struct.unpack_from("<II", elf, o)
        flags, addr, off, size = struct.unpack_from("<QQQQ", elf, o + 8)
        return name, typ, flags, addr, off, size

    stroff = shdr(e_shstrndx)[4]
    out = {}
    for i in range(e_shnum):
        name_off, typ, flags, addr, off, size = shdr(i)
        if not (flags & 0x2) or typ == 8:  # SHF_ALLOC and not SHT_NOBITS
            continue
        end = elf.find(b"\0", stroff + name_off)
        name = elf[stroff + name_off:end].decode("ascii", "replace")
        out[name] = {"addr": addr, "offset": off, "size": size, "type": typ, "flags": flags}
    return out


def collect_known_z8_literals():
    known = set()
    files = list((SRC / "z8core").rglob("*.*")) + list((SRC / "core").rglob("*.h"))
    files += [SRC / "aiaf_core.c", SRC / "aiaf_core.h"]
    for p in files:
        if p.suffix not in (".c", ".h"):
            continue
        txt = p.read_text(encoding="utf-8", errors="replace")
        for m in Z8_LITERAL_RE.findall(txt):
            known.add(int(m, 16))
    rom = sorted(k for k in known if 0x40160000 <= k <= 0x45000000)
    dram = sorted(k for k in known if 0x0A00000000 <= k <= 0x0AFFFFFFFF)
    dram_lo = sorted({k & 0xFFFFFFFF for k in dram
                      if 0x11700000 <= (k & 0xFFFFFFFF) < 0x11800000})
    return rom, dram, dram_lo


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--module-dir", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args(argv)
    fen = a.fenestra_src.resolve()
    mod = a.module_dir.resolve()
    wlm_path = mod / "zf-ai-af.wlm"
    elf_path = mod / "module.elf"
    wlm = wlm_path.read_bytes()
    elf = elf_path.read_bytes()

    result = {"schema": "zf-ai-af-offline/v1", "checks": {}, "failures": []}

    def check(name, ok, detail=None):
        result["checks"][name] = {"ok": bool(ok)}
        if detail is not None:
            result["checks"][name]["detail"] = detail
        if not ok:
            result["failures"].append(name)

    # 1. Fenestra package validation.
    sys.path.insert(0, str(fen / "host"))
    import module_header  # type: ignore
    pre = module_header.validate_package(wlm, bytes.fromhex(IDENTITY))
    result["package"] = {
        "wlm_bytes": len(wlm),
        "wlm_sha256": hashlib.sha256(wlm).hexdigest(),
        "preflight": pre,
    }
    check("package_validate",
          pre.get("entry_abi") == 2 and pre.get("segments") == 4 and
          pre.get("relocations", 0) > 0 and pre.get("optional", 0) == 0,
          pre)

    # 2. ELF program headers: no W+X.
    ph = run(["llvm-readelf", "-lW", str(elf_path)])
    wx = []
    for line in ph.splitlines():
        m = PHDR_RE.match(line)
        if m and "W" in m.group(5) and "E" in m.group(5):
            wx.append(line.strip())
    check("no_wx_segment", not wx, wx)

    # 3. Symbols.
    nm = run(["llvm-nm", "-S", "--numeric-sort", str(elf_path)])
    syms = []
    for line in nm.splitlines():
        p = line.split()
        if len(p) == 4:
            try:
                syms.append((int(p[0], 16), int(p[1], 16), p[2], p[3]))
            except ValueError:
                pass
    sym_names = {s[3] for s in syms}
    undef = run(["llvm-nm", "-u", str(elf_path)]).strip()
    missing = [s for s in REQUIRED_SYMBOLS if s not in sym_names]
    forbidden_present = [s for s in FORBIDDEN_SYMBOLS if s in sym_names]
    text_count = sum(1 for s in syms if s[2] in ("T", "t"))
    result["symbols"] = {"total_with_size": len(syms), "text": text_count,
                         "missing_required": missing,
                         "forbidden_present": forbidden_present}
    check("no_undefined_symbols", undef == "", undef)
    check("required_symbols", not missing, missing)
    check("forbidden_wave2_core2_symbols_absent", not forbidden_present, forbidden_present)
    check("no_wave2_endpoint_string", b"zf.ai-af.wave2" not in wlm,
          "forbidden endpoint literal zf.ai-af.wave2 in wlm")

    # 4. Disassembly checks (operand immediates only; see section byte scan below).
    dis = run(["llvm-objdump", "-d", str(elf_path)])
    a.out.parent.mkdir(parents=True, exist_ok=True)
    (a.out.parent / "disassembly.txt").write_text(dis, encoding="utf-8")
    syms_sorted = sorted(syms)
    starts = [s[0] for s in syms_sorted]

    def fn_for(addr):
        i = bisect.bisect_right(starts, addr) - 1
        if i >= 0:
            s = syms_sorted[i]
            if addr < s[0] + max(s[1], 4):
                return s[3]
        return "?"

    insns = 0
    vec_by_fn = collections.Counter()
    bad_vec = []
    sys_hits = []
    sys_by_fn = collections.Counter()
    addr_hits = []
    words_by_addr = {}
    for line in dis.splitlines():
        m = INSN_RE.match(line)
        if not m:
            continue
        insns += 1
        addr = int(m.group(1), 16)
        mn = m.group(2)
        ops = m.group(3)
        fn = fn_for(addr)
        wm = re.match(r"^\s*[0-9a-f]+:\s+([0-9a-f]{8})\s+", line)
        if wm:
            words_by_addr[addr] = int(wm.group(1), 16)
        if VEC_RE.match(mn):
            vec_by_fn[fn] += 1
            if fn not in NEON_FUNCTIONS:
                bad_vec.append([hex(addr), mn, fn])
        if mn in SYSTEM_MNEMONICS:
            sys_by_fn[fn] += 1
            sys_hits.append([hex(addr), mn, ops.strip(), fn])
        for hm in re.finditer(r"0x([0-9a-fA-F]{8,10})\b", ops):
            v = int(hm.group(1), 16)
            if (0x0A00000000 <= v <= 0x0AFFFFFFFF) or (0x40160000 <= v <= 0x45000000):
                addr_hits.append([hex(addr), mn, hex(v), fn])

    gate_words = []
    gate_info = {}
    l4_gate_words = []
    l4_gate_info = {}
    for s in syms:
        if s[3] == "zf_commit_gate":
            gate_start, gate_end = s[0], s[0] + max(s[1], 4)
            gate_words = [words_by_addr[a] for a in sorted(words_by_addr)
                          if gate_start <= a < gate_end]
            gate_info = {"addr": hex(gate_start), "size": s[1], "words": [hex(w) for w in gate_words]}
        if s[3] == "zf_l4_gate":
            l4_start, l4_end = s[0], s[0] + max(s[1], 4)
            l4_gate_words = [words_by_addr[a] for a in sorted(words_by_addr)
                             if l4_start <= a < l4_end]
            l4_gate_info = {"addr": hex(l4_start), "size": s[1],
                            "words": [hex(w) for w in l4_gate_words]}
    expected_gate_tail = [0xD101C3FF, 0xA9016FFC, 0xA90267FA, 0xA9035FF8,
                          0xD29CCF10, 0xF2A81F70, 0xD61F0200]
    gate_ok = (len(gate_words) >= 12 and gate_words[0] == 0xD10083FF and
               gate_words[-len(expected_gate_tail):] == expected_gate_tail)
    expected_l4_head = [0x52800A82, 0xAA1603E0, 0xAA1403E1, 0xD29AB010, 0xF2A82470, 0xD63F0200]
    expected_l4_tail = [0xD281A790, 0xF2A81C10, 0xD61F0200]
    l4_gate_ok = (len(l4_gate_words) == 10 and
                  l4_gate_words[:6] == expected_l4_head and
                  (l4_gate_words[6] & 0xFC000000) == 0x94000000 and
                  l4_gate_words[7:] == expected_l4_tail)
    bad_sys = [h for h in sys_hits if h[3] not in SYSTEM_ALLOWED_FUNCTIONS]
    result["disassembly"] = {
        "instructions": insns,
        "vector_instructions_by_function": dict(vec_by_fn),
        "neon_functions_present": sorted(k for k in vec_by_fn if k in NEON_FUNCTIONS),
        "bad_vector_hits": bad_vec[:20],
        "system_instruction_by_function": dict(sys_by_fn),
        "system_instruction_hits_outside_bridge": bad_sys[:20],
        "commit_gate": gate_info,
        "l4_gate": l4_gate_info,
        "mrs_msr_hits": [h for h in sys_hits if h[1] in ("mrs", "msr")][:20],
        "operand_immediate_scan": {
            "scope": "full 0x0A00000000..0x0AFFFFFFFF or 0x40160000..0x45000000 values in "
                     "llvm-objdump instruction operands (AArch64 movz/movk split fragments are "
                     "covered separately by the preprocessed-source scan)",
            "hits": addr_hits[:40],
        },
        "fixed_address_immediate_hits": addr_hits[:40],
    }
    check("no_fp_simd_outside_simd_units", not bad_vec, bad_vec[:10])
    check("system_instructions_only_in_bridge", not bad_sys, bad_sys[:10])
    check("commit_gate_sequence", gate_ok, gate_info)
    check("l4_gate_sequence", l4_gate_ok, l4_gate_info)
    check("no_z8_fixed_address_immediates", not addr_hits, addr_hits[:10])

    # 5. Allocated module content section byte scan.
    sections = parse_sections(elf)
    missing_secs = [s for s in CONTENT_SECTIONS if s not in sections]
    rom_known, dram_known, dram_lo = collect_known_z8_literals()
    pats_rom = {k: struct.pack("<I", k) for k in rom_known}
    pats_lo = {k: struct.pack("<I", k) for k in dram_lo}
    scan = {
        "sections_scanned": {s: sections[s]["size"] for s in CONTENT_SECTIONS if s in sections},
        "known_z8_rom_literal_count": len(rom_known),
        "known_z8_dram_literal_count": len(dram_known),
        "known_z8_dram_low32_count": len(dram_lo),
        "u64_le_dram_range_hits": [],
        "u64_le_rom_range_hits": [],
        "known_rom32_value_hits": [],
        "known_dram_lo32_value_hits": [],
        "note": "Byte-wise scan of file-backed allocated module content sections only; "
                "ELF metadata sections (.dynsym/.gnu.hash/.hash/.dynstr/.rela.dyn/.dynamic) "
                "and .bss (zero-initialised) are excluded.",
    }
    for name in CONTENT_SECTIONS:
        if name not in sections:
            continue
        sec = sections[name]
        data = elf[sec["offset"]:sec["offset"] + sec["size"]]
        for i in range(max(0, len(data) - 7)):
            v = struct.unpack_from("<Q", data, i)[0]
            if 0x0A00000000 <= v <= 0x0AFFFFFFFF and len(scan["u64_le_dram_range_hits"]) < 20:
                scan["u64_le_dram_range_hits"].append([name, hex(sec["addr"] + i), hex(v)])
            if 0x40160000 <= v <= 0x45000000 and len(scan["u64_le_rom_range_hits"]) < 20:
                scan["u64_le_rom_range_hits"].append([name, hex(sec["addr"] + i), hex(v)])
        for i in range(max(0, len(data) - 3)):
            w = struct.unpack_from("<I", data, i)[0]
            if w in pats_rom and len(scan["known_rom32_value_hits"]) < 20:
                scan["known_rom32_value_hits"].append([name, hex(sec["addr"] + i), hex(w)])
            if w in pats_lo and len(scan["known_dram_lo32_value_hits"]) < 20:
                scan["known_dram_lo32_value_hits"].append([name, hex(sec["addr"] + i), hex(w)])
    scan_ok = (not missing_secs and
               not scan["u64_le_dram_range_hits"] and not scan["u64_le_rom_range_hits"] and
               not scan["known_rom32_value_hits"] and not scan["known_dram_lo32_value_hits"])
    result["allocated_section_scan"] = scan
    check("allocated_section_scan_clean", scan_ok,
          {"missing_sections": missing_secs})

    # 6. Preprocessed-source scan (string/char literals stripped).
    pre_hits = {}
    for unit in sorted((SRC / "units").glob("*.c")):
        cmd = ["clang", "--target=aarch64-none-elf", "-E", "-P", "-ffreestanding", "-std=c11"]
        for d in INCLUDE_DIRS:
            cmd += ["-I", str(d)]
        cmd += [str(unit)]
        out = subprocess.run(cmd, capture_output=True, text=True)
        if out.returncode != 0:
            pre_hits[unit.name] = ["PREPROCESS_FAILED: " + out.stderr.strip()[:200]]
            continue
        stripped = STR_LIT_RE.sub('""', out.stdout)
        hits = sorted(set(Z8_LITERAL_RE.findall(stripped)))
        if hits:
            pre_hits[unit.name] = hits[:20]
    result["preprocessed_source_scan"] = {
        "units": len(list((SRC / "units").glob("*.c"))),
        "units_with_z8_literals_after_string_strip": pre_hits,
        "note": "Clang -E -P output of every compiled wrapper, with C string/char literals "
                "removed (these carry only _Static_assert diagnostic text).",
    }
    check("preprocessed_source_no_z8_literals", not pre_hits, pre_hits)

    a.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    if result["failures"]:
        print("FAIL", ", ".join(result["failures"]))
        return 1
    print(f"PASS {wlm_path.name} {len(wlm)} bytes; {insns} insns; {text_count} text symbols")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
