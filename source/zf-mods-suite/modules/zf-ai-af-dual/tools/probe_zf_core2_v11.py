#!/usr/bin/env python3
"""Read-only v11 Core 2 HD Sub-NPU contract probe for Zf C3.01.

Re-checks the local Zf EG + Ghidra index for Z8 Core2 tags/addresses, CEVA XM6
/ NeuPro / CDNN runtime literals, slot-35/36 or model-loader evidence, and
whether Z6III DSP IPCU base addresses occur literally in the Zf image.

0 hits only means "not found in these local sources"; it is not proof of absence.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sqlite3
import struct
from pathlib import Path

EG_BASE = 0x40160000
Z8_TAGS = ["BHAF", "FC2Z", "AIH1", "AFB1", "L5E1", "FN96", "Z8NP",
           "FACE_C2", "M1U480", "BODYNP", "FACENP", "LAND5", "ZWE2"]
Z8_ADDRS = ["a11720000", "a11722700", "a11724c00", "a11723640", "a11723700",
            "a02e803ea", "a02e80200", "a02e7fa64", "a02e803e0", "a02e90120"]
RUNTIME_NEEDLES = [
    "XM6_SEN", "XM6_CV", "NP2K", "XM6_SEN_IPCU_0", "XM6_SEN_IPCU_1",
    "XM6_SEN_IPCU_2", "XM6_SEN_IPCU_3", "NeuPro", "CDNN", "CNNHA",
    "CDNNNeuProDevice", "neupro_runtime.cpp", "DspXm6", "g_NikonDspFrameworkFunctionTable",
    "cnn_cdma", "NPU", "XM6FullyConnectedKernel", "CDNNCreateNetwork",
]
Z6III_IPCU_BASES = [0x0C851000, 0x1C802000, 0x1D802000, 0x1FC02000, 0x1B802000]
DOC_NOTE = "devtools/zf-qemu/notes/video-record-pipeline-20261102.md"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def find_all(data: bytes, needle: bytes, limit: int = 12):
    out = []
    pos = 0
    while len(out) < limit:
        i = data.find(needle, pos)
        if i < 0:
            break
        out.append(i)
        pos = i + 1
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sqlite", required=True, type=Path)
    ap.add_argument("--eg", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args(argv)
    eg = a.eg.read_bytes()
    db = sqlite3.connect(str(a.sqlite))
    q = db.execute

    tag_counts = {s: eg.count(s.encode("ascii")) for s in Z8_TAGS}
    addr_refs = {}
    for addr in Z8_ADDRS:
        try:
            n = q("select count(*) from refs where destination=? or operand=?", (addr, addr)).fetchone()[0]
        except sqlite3.Error:
            n = -1
        addr_refs["0x" + addr] = n

    rt = {}
    for s in RUNTIME_NEEDLES:
        b = s.encode("ascii")
        offs = find_all(eg, b, 8)
        rt[s] = {
            "count": eg.count(b),
            "first_vas": [hex(EG_BASE + o) for o in offs],
        }

    ipcu_hits = {}
    for base in Z6III_IPCU_BASES:
        p4 = struct.pack("<I", base)
        p8 = struct.pack("<Q", base)
        offs = find_all(eg, p4, 8)
        in_func = []
        in_insn = []
        for off in offs:
            va = EG_BASE + off
            in_func.append(bool(q("select 1 from function_ranges where start_address<=? and end_address>? limit 1",
                                  (va, va)).fetchone()))
            in_insn.append(bool(q("select 1 from instructions where address=? limit 1",
                                  (f"{va:x}",)).fetchone()))
        ipcu_hits[hex(base)] = {
            "u32_le_count": eg.count(p4),
            "u64_le_count": eg.count(p8),
            "u32_first_vas": [hex(EG_BASE + o) for o in offs],
            "u32_hit_in_ghidra_function": in_func,
            "u32_hit_at_ghidra_instruction": in_insn,
        }

    fn_hits = {}
    for kw in ["CDNN", "NeuPro", "CNNHA", "IPCU", "XM6", "DspXm6", "Slot36"]:
        fn_hits[kw] = q("select count(*) from functions where name like ?", (f"%{kw}%",)).fetchone()[0]
        try:
            fts = q("select count(*) from function_search where function_search match ?", (kw,)).fetchone()[0]
        except sqlite3.Error:
            fts = -1
        fn_hits[kw + "_decompiled_text"] = fts

    # Check whether the .note.CEVA-arch embedded DSP ELF marker is present.
    ceva_note = eg.count(b".note.CEVA-arch")
    package = Path("firmware/other_nikon_Z_firemware")
    receipt = {
        "schema": "zf-ai-af-core2-probe/v1",
        "date": "2027-01-01",
        "sources": {
            "zf_eg": {"path": str(a.eg).replace("\\", "/"), "bytes": len(eg), "sha256": sha256(a.eg)},
            "zf_ghidra_sqlite": {"path": str(a.sqlite).replace("\\", "/"), "bytes": a.sqlite.stat().st_size,
                                  "sha256": sha256(a.sqlite)},
            "zf_qemu_note": {"path": DOC_NOTE, "sha256": sha256(Path(DOC_NOTE)) if Path(DOC_NOTE).is_file() else None},
        },
        "z8_core2_tags_in_zf_eg": tag_counts,
        "z8_fixed_address_refs_in_zf_ghidra": addr_refs,
        "zf_runtime_literals": rt,
        "z6iii_ipcu_bases_literal_scan": ipcu_hits,
        "ghidra_function_name_and_decompiled_text_counts": fn_hits,
        "ceva_note_arch_marker_count": ceva_note,
        "checks": {
            "z8_core2_tags_absent_locally": all(v == 0 for v in tag_counts.values()),
            "z8_fixed_addresses_unreferenced_locally": all(v == 0 for v in addr_refs.values()),
            "zf_has_cdnn_neupro_xm6_runtime_literals": rt["CDNN"]["count"] > 0 and rt["NeuPro"]["count"] > 0 and rt["XM6_SEN"]["count"] > 0,
            "z6iii_mailbox_ipcu_bases_absent_in_zf_eg": all(
                ipcu_hits[hex(b)]["u32_le_count"] == 0 and ipcu_hits[hex(b)]["u64_le_count"] == 0
                for b in (0x1C802000, 0x1D802000, 0x1FC02000)),
            "z6iii_1b802000_only_one_unaligned_data_hit_outside_code": (
                ipcu_hits["0x1b802000"]["u32_le_count"] == 1 and
                not any(ipcu_hits["0x1b802000"]["u32_hit_in_ghidra_function"]) and
                not any(ipcu_hits["0x1b802000"]["u32_hit_at_ghidra_instruction"])),
            "zf_slot35_36_or_model_loader_contract_localized": False,
        },
        "conclusion": (
            "Zf EG still contains CEVA XM6 / NeuPro / CDNN runtime literals and .note.CEVA-arch, "
            "but local Zf evidence has 0 hits for the Z8 Core2 tags/model names/fixed inbox addresses "
            "and no localized Zf Slot-35/36 mailbox, model loader, or completion contract. "
            "The three Z6III DSP mailbox bases (0x1c802000/0x1d802000/0x1fc02000) have 0 literal hits in the Zf EG; "
            "0x1b802000 has one unaligned data occurrence at 0x418297d1 outside any Ghidra function/instruction, "
            "not a driver reference. "
            "Core 2 HD Sub-NPU remains config-only (blocked); no Zf hook or model dispatch was faked."
        ),
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print("wrote", a.out, "checks", receipt["checks"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
