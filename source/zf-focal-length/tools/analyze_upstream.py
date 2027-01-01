#!/usr/bin/env python3
"""Decode and record the upstream QHXWL/zf-mods focal-length feature (29-focal-length).

Offline/read-only. Applies the upstream record ops (x/c/l/z/k) to the stock
Nikon Zf C3.01 EG image, verifies every preimage hash, dumps the patched bytes
of the three code sites, the cave block and the data block, and records
disassembly with capstone when available.

Usage:
  python plugin/zf-focal-length/tools/analyze_upstream.py \
    --zf-mods-src tmp/zf-mods-src \
    --stock-eg tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin \
    --out plugin/zf-focal-length/evidence/upstream_decode.json
"""
from __future__ import annotations
import argparse, hashlib, json, struct, sys
from pathlib import Path

CODE_BASE, DATA_DELTA = 0x40160000, 0x9FE091000
FEATURE = "scripts/library/features/29-focal-length.json"
SITE_VAS = (0x40428af4, 0x4044335c, 0x4044342c)


def eg_off(va: int) -> int:
    return va - CODE_BASE if va < 0xA0000000 else va - DATA_DELTA


def resolve(payload, stock):
    out = {}
    for r in payload["records"]:
        va = int(r[0], 16); ln = r[1]; sha16 = r[2]; ops = r[3]
        o = eg_off(va); orig = stock[o:o + ln]
        if hashlib.sha256(orig).hexdigest()[:16] != sha16:
            raise SystemExit(f"preimage mismatch at {va:#x}")
        res = bytearray(orig); p = 0
        for op in ops:
            k = op[0]
            if k == "x":
                m = bytes.fromhex(op[1]); n = len(m)
                res[p:p + n] = bytes(a ^ b for a, b in zip(orig[p:p + n], m)); p += n
            elif k == "c":
                src, n = op[1], op[2]; res[p:p + n] = stock[src:src + n]; p += n
            elif k == "l":
                b = bytes.fromhex(op[1]); n = len(b); res[p:p + n] = b; p += n
            elif k == "z":
                n = op[1]; res[p:p + n] = bytes(n); p += n
            elif k == "k":
                p += op[1]
            else:
                raise SystemExit("unknown op " + k)
        if p != ln:
            raise SystemExit(f"op length {va:#x} {p} != {ln}")
        out[va] = (ln, bytes(orig), bytes(res))
    return out


def disasm(buf: bytes, va: int, md):
    rows = []
    for i in md.disasm(buf, va):
        rows.append({"va": i.address, "word": i.bytes.hex(), "asm": f"{i.mnemonic} {i.op_str}".strip()})
    return rows


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--zf-mods-src", type=Path, default=Path("tmp/zf-mods-src"))
    ap.add_argument("--stock-eg", type=Path, default=Path("tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin"))
    ap.add_argument("--out", type=Path, default=Path("plugin/zf-focal-length/evidence/upstream_decode.json"))
    a = ap.parse_args()
    for cand in (a.stock_eg.resolve().parent.parent / "pydeps", Path("tmp/pydeps")):
        if (cand / "capstone").is_dir():
            sys.path.insert(0, str(cand))
    stock = a.stock_eg.read_bytes()
    if hashlib.sha256(stock).hexdigest() != "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08":
        raise SystemExit("stock EG sha mismatch")
    feat_path = a.zf_mods_src / FEATURE
    payload = json.loads(feat_path.read_text(encoding="utf-8"))
    patched = resolve(payload, stock)
    try:
        from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
        md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    except Exception:
        md = None
    rec = {
        "source": {
            "feature_json": FEATURE,
            "feature_sha256": hashlib.sha256(feat_path.read_bytes()).hexdigest(),
            "stock_eg_sha256": hashlib.sha256(stock).hexdigest(),
            "stock_eg_bytes": len(stock),
        },
        "records": [], "sites": {}, "cave": {}, "data": {},
    }
    for va, (ln, orig, new) in patched.items():
        rec["records"].append({"va": hex(va), "bytes": ln,
                               "orig_sha256_16": hashlib.sha256(orig).hexdigest()[:16],
                               "changed": sum(1 for x, y in zip(orig, new) if x != y)})
    for va in SITE_VAS:
        ln, orig, new = patched[va]
        rec["sites"][hex(va)] = {
            "orig_word": orig.hex(), "new_word": new.hex(),
            "orig_dis": disasm(orig, va, md) if md else None,
            "new_dis": disasm(new, va, md) if md else None,
            "orig_branch_target": None,
        }
        if md:
            ins = next(iter(md.disasm(new, va)), None)
            if ins and ins.mnemonic in ("b", "bl"):
                imm = struct.unpack_from("<I", new, 0)[0] & 0x03FFFFFF
                if imm & 0x02000000: imm -= 0x04000000
                rec["sites"][hex(va)]["orig_branch_target"] = hex(va + imm * 4)
    cave_o, cave_n = patched[0x408f5000][1], patched[0x408f5000][2]
    rec["cave"] = {"va": "0x408f5000", "bytes": len(cave_n),
                   "patched_sha256": hashlib.sha256(cave_n).hexdigest(),
                   "hex": cave_n.hex(),
                   "disasm_nonzero": None}
    if md:
        rows = []
        i = 0
        while i < len(cave_n):
            w = struct.unpack_from("<I", cave_n, i)[0]
            if w == 0:
                i += 4; continue
            j = i
            while j < len(cave_n) and struct.unpack_from("<I", cave_n, j)[0] != 0:
                j += 4
            rows.extend(disasm(cave_n[i:j], 0x408f5000 + i, md))
            i = j
        rec["cave"]["disasm_nonzero"] = rows
    data_o, data_n = patched[0x408f7000][1], patched[0x408f7000][2]
    # stock origin of the 1760-byte data block (first 88 bytes identical to stock)
    stock_at = stock.find(data_n[:88])
    rec["data"] = {"va": "0x408f7000", "bytes": len(data_n),
                   "patched_sha256": hashlib.sha256(data_n).hexdigest(),
                   "stock_origin_va": hex(stock_at + CODE_BASE) if stock_at >= 0 else None,
                   "changed_bytes": sum(1 for x, y in zip(data_o, data_n) if x != y),
                   "hex": data_n.hex()}
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(rec, indent=1) + "\n", encoding="utf-8")
    print("wrote", a.out)
    print("sites:", {k: (v["orig_word"], v["new_word"], v["orig_branch_target"]) for k, v in rec["sites"].items()})
    print("cave patched sha256:", rec["cave"]["patched_sha256"])
    print("data stock origin:", rec["data"]["stock_origin_va"], "changed:", rec["data"]["changed_bytes"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
