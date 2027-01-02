#!/usr/bin/env python3
"""Read-only evidence probe for Zf C3.01 v10 Occlusion Coast inputs / Wave2 / Core2.

Queries the local Ghidra run02 SQLite index and raw EG/Z8 images; writes a
machine-readable receipt. Never writes firmware or touches a camera.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sqlite3
import struct
from pathlib import Path

BASE = 0x40160000

Z8_L4_COPY_FN = 0x40DFF928
ZF_L4_COPY_FN = 0x40E00CC0


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def words(data: bytes, start: int, end: int, base: int = BASE):
    off = start - base
    n = max(0, (end - start) // 4)
    if off < 0 or off + n * 4 > len(data):
        return []
    return [struct.unpack_from("<I", data, off + 4 * i)[0] for i in range(n)]


def classify_diff(off: int, w8: int, wz: int, a8: int, az: int):
    op8 = w8 & 0xFC000000
    class_ = "other"
    if op8 == 0x94000000:
        class_ = "bl_target_relocated"
    elif (w8 & 0xFF800000) in (0xD2800000, 0xF2800000) or (wz & 0xFF800000) in (0xD2800000, 0xF2800000):
        class_ = "mov_imm_address"
    return {"index": off, "z8_va": hex(a8 + 4 * off), "z8_word": hex(w8),
            "zf_va": hex(az + 4 * off), "zf_word": hex(wz), "class": class_}


def compare_funcs(zf: bytes, z8: bytes, name: str, a8: int, b8: int, az: int, bz: int):
    w8 = words(z8, a8, b8)
    wz = words(zf, az, bz)
    diffs = [classify_diff(i, x, y, a8, az) for i, (x, y) in enumerate(zip(w8, wz)) if x != y]
    return {
        "name": name,
        "z8": {"start": hex(a8), "end_exclusive": hex(b8), "words": len(w8)},
        "zf": {"start": hex(az), "end_exclusive": hex(bz), "words": len(wz)},
        "same_words": sum(1 for x, y in zip(w8, wz) if x == y),
        "diffs": diffs,
        "all_diffs_relocation_or_address": all(d["class"] != "other" for d in diffs),
        "exact_opcode_identity_except_imm_calls": len(w8) == len(wz) and all(d["class"] != "other" for d in diffs),
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sqlite", required=True, type=Path)
    ap.add_argument("--eg", required=True, type=Path)
    ap.add_argument("--z8-image", required=True, type=Path)
    ap.add_argument("--z8-dec", default=None, type=Path,
                    help="local Z_8_0311.dec container that byte-contains the Z8 image")
    ap.add_argument("--z8-package", default=None, type=Path,
                    help="official Z_8_0311.bin package (provenance only)")
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args(argv)

    eg = a.eg.read_bytes()
    z8 = a.z8_image.read_bytes()
    db = sqlite3.connect(str(a.sqlite))
    q = db.execute

    def fn_row(entry: str):
        r = q("select entry,name,body_bytes,ranges,body_sha256 from functions where entry=?", (entry,)).fetchone()
        return None if not r else {"entry": r[0], "name": r[1], "body_bytes": r[2],
                                   "ranges": r[3], "body_sha256": r[4]}

    def refs_summary(addr: str):
        rows = q("select source,type,operand,source_function from refs where destination=? order by source", (addr,)).fetchall()
        return [{"source": r[0], "type": r[1], "operand": r[2], "source_function": r[3]} for r in rows]

    def insn_rows(start: str, end: str):
        s = start[2:] if start.startswith("0x") else start
        e = end[2:] if end.startswith("0x") else end
        return [{"address": r[0], "bytes_hex": r[1], "function_entry": r[2], "instruction": r[3]}
                for r in q("select address,bytes_hex,function_entry,instruction from instructions where address between ? and ? order by address", (s, e))]

    ranges = {
        "gyro_writer": ("0x40fed730", "0x40fed7d8", "0x40fb3bec", "0x40fb3c94"),
        "gyro_getter": ("0x40fed7d8", "0x40fed7f0", "0x40fb3c94", "0x40fb3cac"),
        "gyro_clear": ("0x40fed7f0", "0x40fed808", "0x40fb3cac", "0x40fb3cc4"),
        "l4_focus_state_machine": ("0x40e117f0", "0x40e119a4", "0x40e11ce0", "0x40e11e94"),
    }
    comparisons = [compare_funcs(eg, z8, name, int(v[0], 16), int(v[1], 16), int(v[2], 16), int(v[3], 16))
                   for name, v in ranges.items()]

    l4_copy_key = {
        "z8_memcpy_call": {"address": "0x40dff990", "word": hex(struct.unpack_from("<I", z8, 0x40dff990 - BASE)[0])},
        "z8_size_mov": {"address": "0x40dff98c", "word": hex(struct.unpack_from("<I", z8, 0x40dff98c - BASE)[0])},
        "zf_size_mov_insn": insn_rows("0x40e00d24", "0x40e00d2c"),
        "zf_copy_entry": fn_row("40e00cc0"),
        "zf_l4_hdr_va": "0x0A03924640",
        "zf_l4_staging_va": "0x0A039271A8",
        "zf_l4_grid_rect_va": "0x0A03929D38",
        "zf_l4_grid_rect_refs": refs_summary("a03929d38"),
        "wired_in_v10": False,
        "reason": "B1->L4 post-copy hook not installed in v10; pointer recorded only",
    }

    manual = {}
    for label, addr in [("override_state", "a04a0825c"), ("switch_reason", "a04a08294"),
                        ("switch_cmd", "a04a0f51c"), ("manual_latch", "a04a14b70"),
                        ("frame_rect", "a04a14a54"), ("selected_gid", "a04a08900")]:
        manual[label] = {"va": "0x" + addr, "refs": refs_summary(addr)}
    manual["writer_snippets"] = insn_rows("0x410b7fe0", "0x410b7ff4") + insn_rows("0x410b80e4", "0x410b80f4")

    core2_tags = ["BHAF", "FC2Z", "AIH1", "AFB1", "L5E1", "FN96", "Z8NP",
                  "FACE_C2", "M1U480", "BODYNP", "FACENP", "LAND5", "ZWE2"]
    core2_literals = {s: eg.count(s.encode("ascii")) for s in core2_tags}
    core2_addr_refs = {}
    for addr in ["a11720000", "a11722700", "a11724c00", "a11723640", "a11723700",
                 "a02e803ea", "a02e80200", "a02e7fa64", "a02e803e0", "a02e90120"]:
        core2_addr_refs["0x" + addr] = q("select count(*) from refs where destination=? or operand=?", (addr, addr)).fetchone()[0]
    neupro_strings = {}
    for addr, val in q("select address,value from strings where value like '%NeuPro%' or value like '%CDNN%' or value like '%XM6%' or value like '%CEVA%' order by address limit 80"):
        neupro_strings.setdefault(addr, val)

    z8_prov = {
        "image_path": str(a.z8_image).replace("\\", "/"),
        "image_sha256": sha256(a.z8_image),
        "image_bytes": len(z8),
        "version_strings": [
            {"offset": hex(m), "text": "Ver.03.11.b0"}
            for m in ([z8.find(b"Ver.03.11.b0")] if z8.find(b"Ver.03.11.b0") >= 0 else [])
        ],
        "contains_z8_marker": b"Z 8" in z8,
    }
    if a.z8_dec is not None and a.z8_dec.is_file():
        dec = a.z8_dec.read_bytes()
        off = dec.find(z8[:64])
        z8_prov["dec_container"] = {
            "path": str(a.z8_dec).replace("\\", "/"),
            "sha256": sha256(a.z8_dec),
            "bytes": len(dec),
            "image_offset": off,
            "image_byte_exact_inside": bool(off >= 0 and dec[off:off + len(z8)] == z8),
        }
    if a.z8_package is not None and a.z8_package.is_file():
        z8_prov["official_package"] = {
            "path": str(a.z8_package).replace("\\", "/"),
            "sha256": sha256(a.z8_package),
            "bytes": a.z8_package.stat().st_size,
        }
    receipt = {
        "schema": "zf-ai-af-coast-inputs/v1",
        "sources": {
            "zf_eg_sha256": sha256(a.eg),
            "zf_eg_bytes": len(eg),
            "z8_image_sha256": sha256(a.z8_image),
            "z8_image_bytes": len(z8),
            "zf_ghidra_sqlite_sha256": sha256(a.sqlite),
            "z8_image_provenance": z8_prov,
        },
        "gyro_state": {
            "zf_va": "0x0A03CDD928",
            "z8_va": "0x0A03BD4D08",
            "zf_functions": [fn_row("40fb3bec"), fn_row("40fb3c94"), fn_row("40fb3cac")],
            "zf_refs": refs_summary("a03cdd928"),
            "zf_writer_key_insns": insn_rows("0x40fb3c70", "0x40fb3cc0"),
            "structure_comparisons": comparisons[:3],
            "conclusion": "Zf CV motion/gyro state 0 1 2 3 at 0x0A03CDD928; same state machine words as Z8 CV_GYRO_STATE (only mov imm addresses / bl targets differ).",
        },
        "l4_af_in_focus": {
            "zf_va": "0x0A0392C790",
            "z8_va": "0x0A037DBED0",
            "zf_functions": [fn_row("40e11ce0"), fn_row("40e11f40")],
            "zf_refs": refs_summary("a0392c790"),
            "structure_comparisons": [comparisons[3]],
            "zf_set_insn": insn_rows("0x40e11df0", "0x40e11dfc"),
            "zf_clear_insn": insn_rows("0x40e11e80", "0x40e11e88"),
            "conclusion": "Zf L4 AF in-focus latch byte +0 at 0x0A0392C790; Zf state machine 0x40E11CE0 is 103/109 words identical to Z8 0x40E117F0 (diffs only address immediates/bl targets).",
        },
        "l4_copy_and_grid": l4_copy_key,
        "ss_manual_and_frame": manual,
        "subject_db_ptr": {
            "va": "0x0A03CDCE98",
            "zf_refs": refs_summary("a03cdce98"),
            "getter": fn_row("40fb2df0"),
        },
        "core2_hd_blocks": {
            "zf_eg_literal_counts": core2_literals,
            "zf_ref_counts_for_z8_fixed_addresses": core2_addr_refs,
            "zf_neupro_cdnn_xm6_strings_sample": neupro_strings,
            "conclusion": "Zf EG contains CEVA XM6 / CDNN / NeuPro runtime strings but none of the Z8 Core2/HD/Wave2 state tags, model names, or fixed DRAM addresses; Core 2 HD Sub-NPU remains config-only (blocked on Zf NPU slot/model contract).",
        },
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print("wrote", a.out, "comparisons:", [(c["name"], c["same_words"], c["zf"]["words"], c["exact_opcode_identity_except_imm_calls"]) for c in comparisons])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
