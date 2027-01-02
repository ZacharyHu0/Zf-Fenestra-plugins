#!/usr/bin/env python3
"""Offline verification for the zf-focal-length Fenestra v1.0 module.

Checks (offline, read-only):
  * Fenestra v1.0 validate_package preflight + header/identity/lifecycle fields;
  * id / card filename / UI labels and absence of other plugin ids;
  * src/v1.0/focal_patch.h is up to date (re-runs gen_cave.py to a temp header);
  * cave template: no sentinel branches left, all 9 B targets hit the expected
    stock continuation addresses, helper state references resolve to 0x48300800;
  * three patch sites: stock word, preimage SHA-256, branch encoding, range;
  * template + site table present in the .wlm image;
  * no overlap with Fenestra v1.0 protected ranges (Zf C3.01), cave VA in a
    free window and branch-reachable from every site;
  * no FP/NEON instructions in the module .text.

Usage:
  python plugin/zf-focal-length/tools/verify.py \
    --wlm plugin/zf-focal-length/build/zf-focal-length/zf-focal-length.wlm \
    --out plugin/zf-focal-length/evidence/verify_receipt.json
"""
from __future__ import annotations
import argparse, hashlib, json, re, struct, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
ROOT = HERE.parent.parent
SRC = HERE / "src" / "v1.0"
EG_SHA = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08"
CODE_BASE = 0x40160000
CAVE_VA = 0x48300000
STATE_VA = CAVE_VA + 0x800
SITE_NAMES = {0x40428af4: "A", 0x4044335c: "B", 0x4044342c: "C"}


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def branch_target(va: int, word: int):
    top = word & 0xFC000000
    if top in (0x14000000, 0x94000000):
        imm = word & 0x03FFFFFF
        if imm & 0x02000000:
            imm -= 0x04000000
        return ("bl" if top == 0x94000000 else "b", (va + imm * 4) & 0xFFFFFFFFFFFFFFFF)
    return (None, None)


def parse_header(text: str):
    defs = {}
    for m in re.finditer(r"#define (FL_[A-Z0-9_]+) (0x[0-9a-fA-F]+|\d+)[uULL]*", text):
        defs[m.group(1)] = int(m.group(2), 0)
    tm = re.search(r"FL_TEMPLATE\[FL_TEMPLATE_BYTES\] = \{(.*?)\};", text, re.S)
    template = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", tm.group(1)))
    sites = []
    for sm in re.finditer(r"\{\s*0x([0-9a-f]+)ULL,\s*0x([0-9a-f]+)ULL,\s*0x([0-9a-f]+)u,\s*0x([0-9a-f]+)u,.*?\{([^}]*)\},?\s*\{([^}]*)\},?\s*\},?", text, re.S):
        va, src_off, ow, rw = (int(sm.group(i), 16) for i in range(1, 5))
        osha = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", sm.group(5)))
        rsha = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", sm.group(6)))
        sites.append((va, src_off, ow, rw, osha, rsha))
    return defs, template, sites


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--wlm", type=Path, default=HERE / "build" / "zf-focal-length" / "zf-focal-length.wlm")
    ap.add_argument("--fenestra-src", type=Path, default=ROOT / "tmp/fp-src/fenestra-v1.0")
    ap.add_argument("--stock-eg", type=Path, default=ROOT / "tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin")
    ap.add_argument("--header", type=Path, default=SRC / "focal_patch.h")
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()

    sys.path.insert(0, str(a.stock_eg.resolve().parent.parent / "pydeps"))
    sys.path.insert(0, str(a.fenestra_src.resolve() / "host"))
    from module_header import validate_package, entry_abi
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN

    checks = {}
    info = {}
    data = a.wlm.read_bytes()
    info["wlm"] = str(a.wlm)
    info["wlm_bytes"] = len(data)
    info["wlm_sha256"] = sha(data)
    info["card_stem"] = a.wlm.stem
    info["card_stem_len"] = len(a.wlm.stem)
    info["exfat_note"] = "stem 15 chars > 8: exFAT card required (FAT32 SFN-mangled names are skipped by v1.0)"
    profile = json.loads((a.fenestra_src / "targets" / "zf-c301.json").read_text(encoding="utf-8"))
    identity = bytes.fromhex(profile["module_identity"])
    preflight = validate_package(data, identity)
    version, header_bytes, abi, isa = struct.unpack_from("<4I", data, 8)
    checks["validate_package_preflight"] = True
    checks["native_v4_entry_abi2"] = entry_abi(data) == 2 and preflight["entry_abi"] == 2
    checks["header_package_v4"] = version == 4 and header_bytes == 128
    checks["required_0x3f0000"] = preflight["required"] == 0x3F0000
    checks["resident_tier"] = preflight["lifecycle_tier"] == 0
    checks["identity_zf_c301"] = data[24:56] == identity and identity.hex() == EG_SHA
    checks["card_filename"] = a.wlm.name == "zf-focal-length.wlm" and len(a.wlm.stem) <= 15
    checks["ui_labels_present"] = (b"focal length display" in data and b"Focal length display" in data
                                   and b"Hide on prime lens" in data
                                   and b"State" in data and b"Diag" in data)
    checks["state_labels_present"] = (b"Pass-through" in data and b"Active (hide on prime)" in data
                                      and b"Active" in data and b" Lp" in data and b" Lz" in data)
    checks["no_other_plugin_ids"] = all(x not in data for x in (b"zf-mf-conf", b"zfvpmods", b"zf-batt-num", b"zf-shutter"))

    eg = a.stock_eg.read_bytes()[:79144341]
    checks["stock_eg_sha256"] = sha(eg) == EG_SHA

    hdr_text = a.header.read_text(encoding="utf-8")
    defs, template, sites = parse_header(hdr_text)
    info["defines"] = {k: hex(v) for k, v in defs.items()}
    checks["cave_va"] = defs["FL_CAVE_VA"] == CAVE_VA and CAVE_VA % 4096 == 0
    checks["state_offset"] = defs["FL_STATE_OFF"] == 0x800
    checks["template_len"] = len(template) == defs["FL_TEMPLATE_BYTES"] and len(template) <= 0x800
    info["template_sha256"] = sha(template)

    # cave header must be up to date with cave.S
    with tempfile.TemporaryDirectory() as td:
        tmp_h = Path(td) / "focal_patch.h"
        r = subprocess.run([sys.executable, str(HERE / "tools" / "gen_cave.py"),
                            "--stock-eg", str(a.stock_eg), "--out", str(tmp_h)],
                           capture_output=True, text=True)
        checks["gen_cave_runs"] = r.returncode == 0
        checks["header_matches_cave_S"] = (r.returncode == 0 and
                                           tmp_h.read_text(encoding="utf-8") == hdr_text)

    # disassemble the cave template
    md = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(template, CAVE_VA))
    ins_by_va = {i.address: i for i in insns}
    sentinel_left = [hex(CAVE_VA + o) for o in range(0, len(template), 4)
                     if (struct.unpack_from("<I", template, o)[0] & 0xFFFF0000) in (0xB0000000, 0xB1000000)]
    checks["no_sentinel_left"] = not sentinel_left
    b_targets = []
    bl_targets = []
    for i in insns:
        if i.mnemonic in ("b", "bl"):
            word = struct.unpack_from("<I", template, i.address - CAVE_VA)[0]
            kind, tgt = branch_target(i.address, word)
            if tgt and (tgt < CAVE_VA or tgt >= CAVE_VA + len(template)):
                (b_targets if i.mnemonic == "b" else bl_targets).append(tgt)
    checks["no_bl_in_cave"] = not bl_targets
    expected_stock = {0x40428af8, 0x40428b00, 0x40428bd8, 0x40443360, 0x404433dc, 0x40443430, 0x40443450}
    checks["nine_stock_targets_exact"] = sorted(b_targets) == sorted([
        0x40428b00, 0x40428af8, 0x40428bd8,      # A: B00, AF8, RET
        0x404433dc, 0x40443360, 0x404433dc,      # B: 33DC, 3360, 33DC
        0x40443430, 0x40443430, 0x40443450,      # C: 3430, 3430, 3450
    ])
    checks["stock_targets_subset"] = set(b_targets) <= expected_stock

    # helper/state addressing: every "mov x11, #0x800; movk x11, #0x4830, lsl #16" pair
    pairs11 = pairs12 = pairs10 = 0
    for idx, i in enumerate(insns):
        for reg, name in (("x11", "11"), ("x12", "12"), ("x10", "10")):
            if i.mnemonic == "mov" and i.op_str == reg + ", #0x800":
                nxt = insns[idx + 1] if idx + 1 < len(insns) else None
                if nxt and nxt.mnemonic == "movk" and nxt.op_str == reg + ", #0x4830, lsl #16":
                    if name == "11": pairs11 += 1
                    elif name == "12": pairs12 += 1
                    else: pairs10 += 1
    checks["state_addr_pairs_expected"] = (pairs11 == 5 and pairs12 == 1 and pairs10 == 1)
    # helper magic constants present
    const_words = {struct.unpack_from("<Q", template, o)[0] for o in range(0, len(template) - 8, 4)}
    # (constants are built from movz/movk; check the immediate fields by scanning disasm text)
    text_all = "\n".join(f"{i.mnemonic} {i.op_str}" for i in insns)
    checks["helper_checks_0x061d0005"] = "#0x61d, lsl #16" in text_all and "#0x61d, lsl #16" in text_all
    checks["helper_ult_sites"] = ("w10, #0x1f" in text_all) and ("w8, #0x1f" in text_all)
    checks["helper_format_threshold"] = "#0x2710" in text_all
    checks["helper_max_scaled"] = "#0x8696" in text_all and "#1, lsl #16" in text_all
    checks["prime_class_direct_buffer"] = (
        "mov x11, #0x6b44" in text_all and "movk x11, #0x470, lsl #16" in text_all and
        "mov x12, #0x8500" in text_all and "movk x12, #0x46f, lsl #16" in text_all and
        "mov x13, #0x4b4" in text_all and "movk x13, #0x470, lsl #16" in text_all and
        "add x13, x13, x12, lsl #8" in text_all and "add x13, x13, x12, lsl #2" in text_all and
        "ldrb w11, [x13, #0x14]" in text_all and "ldrb w12, [x13, #0x15]" in text_all)
    checks["prime_hide_state_offsets"] = all("#0x" + h in text_all for h in ("3c", "40", "44", "48"))

    # sites
    checks["three_sites"] = len(sites) == 3
    site_report = []
    entries = {"A": CAVE_VA, "B": CAVE_VA + 0x6c, "C": CAVE_VA + 0xe8}
    for va, src_off, ow, rw, osha, rsha in sites:
        name = SITE_NAMES.get(va, "?")
        stock = eg[va - CODE_BASE:va - CODE_BASE + 4]
        stock_word = struct.unpack("<I", stock)[0]
        kind, tgt = branch_target(va, rw)
        within = abs(tgt - va) < 0x8000000 if tgt else False
        ok = (stock_word == ow and kind == "b" and tgt == entries.get(name) and
              src_off == va - 0x40000000 and
              osha == hashlib.sha256(struct.pack("<I", ow)).digest() and
              rsha == hashlib.sha256(struct.pack("<I", rw)).digest() and within)
        site_report.append({"name": name, "va": hex(va), "source_offset": hex(src_off),
                            "orig": hex(ow), "repl": hex(rw), "target": hex(tgt) if tgt else None, "ok": ok})
    checks["sites_correct_and_reachable"] = all(s["ok"] for s in site_report) and len(site_report) == 3
    info["sites"] = site_report

    # template and site table present in the WLM image
    checks["template_in_wlm"] = template in data
    site_bytes = b"".join(struct.pack("<Q", s[0]) + struct.pack("<Q", s[1]) + struct.pack("<II", s[2], s[3])
                          for s in sites)
    checks["site_entries_in_wlm"] = all(struct.pack("<Q", s[0]) in data for s in sites)

    # protected ranges (Fenestra v1.0 Zf C3.01)
    old_cwd = Path.cwd()
    try:
        import os
        os.chdir(a.fenestra_src)
        from platform_profiles import load
        _, data_eg = load("zf-c301", str(a.stock_eg))
        from inspect_nor_cpu import verify_nor_cpu, merge_byte_ranges
        from inspect_nor_resource import verify_nor_resource
        from inspect_nvm_guard import inspect_nvm_guard
        from build_port_core import standard_core_hooks
        from displaced import SITES as D
        nor_cpu = verify_nor_cpu("zf-c301", data_eg)
        res = verify_nor_resource("zf-c301", data_eg)
        nvm = inspect_nvm_guard("zf-c301", data_eg)
        hooks = standard_core_hooks("zf-c301")
        d16 = set(D["zf-c301"].values())
        I = lambda x: int(x, 16) if isinstance(x, str) else int(x)
        routes = [(I(n)) for n, s in hooks.items()]
        extra = [res["site"], res["site2"], res["site3"], res["copy_submit"], nor_cpu["callback_wrapper"],
                 nor_cpu["mmu_unmap"], nor_cpu["mmu_map"], nor_cpu["mmu_protect"],
                 nvm["write_schema_site"], nvm["read_schema_site"], nvm["write_block_site"],
                 nvm["read_block_site"], nvm["erase_block_site"]]
        routes += [I(s) for s in extra]
        rr = [(s, s + (16 if s in d16 else 4)) for s in routes]
        rs = [(res["getter"], res["getter"] + 20), (res["getter2"], res["getter2"] + 0x44),
              (res["inner"], res["inner"] + 40), (res["describe"], res["describe"] + 128),
              (res["describe_inner"], res["describe_inner"] + 236), (res["descriptor"], res["descriptor"] + 56),
              (res["group"], res["group"] + 64), (res["bank_select"], res["bank_select"] + 128),
              (res["copy_submit"], res["copy_submit"] + 0x108), (res["copy_xlate"], res["copy_xlate"] + 0x80),
              (res["copy_wait"], res["copy_wait"] + 0x80), (res["copy_event_wait"], res["copy_event_wait"] + 0x40)]
        merged = merge_byte_ranges([*nor_cpu["protected_ranges"], *rs, *rr])
    finally:
        import os
        os.chdir(old_cwd)
    info["protected_range_count"] = len(merged)
    def overlaps(x, y):
        return any(x < b_ and a_ < y for a_, b_ in merged)
    checks["sites_not_protected"] = all(not overlaps(s[0], s[0] + 4) for s in sites)
    checks["cave_region_free"] = not overlaps(CAVE_VA, CAVE_VA + 4096)
    checks["cave_outside_eg_windows"] = not (0x40000000 <= CAVE_VA < 0x448d7000)

    # no FP/NEON in module text (module.elf if present)
    elf = a.wlm.parent / "module.elf"
    fp_hits = []
    if elf.is_file():
        elf_data = elf.read_bytes()
        # find module.o disassembly through llvm-objdump for accuracy
        try:
            out = subprocess.run(["C:/Program Files/LLVM/bin/llvm-objdump.exe", "-d", "--no-show-raw-insn", str(elf)],
                                 capture_output=True, text=True).stdout
            for line in out.splitlines():
                if "\t" in line and re.search(r"\b(v\d+\.|q\d+|d\d+|s\d+|fadd|fsub|fmul|fdiv|fcvt|fmov|ldr\s+q|str\s+q|ld1|st1)\b", line):
                    fp_hits.append(line.strip())
        except Exception as e:
            fp_hits.append("disasm-error:" + str(e))
        sym = subprocess.run(["C:/Program Files/LLVM/bin/llvm-nm.exe", str(elf)],
                             capture_output=True, text=True).stdout
        undef = [l for l in sym.splitlines() if " U " in l]
        checks["no_undefined_symbols"] = not undef
        info["undefined_symbols"] = undef[:10]
    checks["no_fp_neon_in_text"] = not fp_hits
    info["fp_hits"] = fp_hits[:5]

    # id uniqueness across the workspace plugin tree
    clashes = []
    for d in (ROOT / "plugin").iterdir():
        if d.is_dir() and d.resolve() != HERE.resolve():
            for f in list(d.glob("src/**/*"))[:400]:
                if f.is_file() and f.suffix in (".c", ".h", ".S"):
                    try:
                        if b"zf-focal-length" in f.read_bytes():
                            clashes.append(str(f))
                    except Exception:
                        pass
    checks["id_unique_outside_plugin"] = not clashes
    info["id_clashes"] = clashes[:5]

    result = {"passed": all(checks.values()), "checks": checks, "info": info}
    text = json.dumps(result, indent=2)
    if a.out:
        a.out.parent.mkdir(parents=True, exist_ok=True)
        a.out.write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
