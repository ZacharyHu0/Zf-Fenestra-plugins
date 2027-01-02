#!/usr/bin/env python3
"""Offline verification for a built zf-vr-guide WLM (no device operations)."""
from __future__ import annotations
import argparse, hashlib, json, re, shutil, subprocess, sys
from pathlib import Path

def sha256(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""): h.update(c)
    return h.hexdigest()

def find_tool(name: str):
    for c in (shutil.which(name), shutil.which(name + ".exe")):
        if c: return c
    return None

def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", required=True, type=Path)
    ap.add_argument("--out", type=Path)
    a = ap.parse_args(argv)
    b = a.build.resolve()
    wlm = b / "zf-vr-guide.wlm"
    elf = b / "module.elf"
    mj = json.loads((b / "module.json").read_text(encoding="utf-8"))
    receipt = json.loads((b / "build_receipt.json").read_text(encoding="utf-8"))
    res = {"schema": "zf-vr-guide-offline/v1", "build": str(b), "checks": [], "pass": True}
    def chk(name, ok, detail=None):
        res["checks"].append({"name": name, "ok": bool(ok), "detail": detail})
        if not ok: res["pass"] = False
    chk("wlm_exists", wlm.is_file())
    wlm_sha = sha256(wlm)
    chk("receipt_sha_matches", receipt["wlm_sha256"] == wlm_sha, wlm_sha)
    mod = mj["modules"][0]
    chk("module_id", mod["id"] == "zf-vr-guide")
    chk("card_filename", mod["file"] == "zf-vr-guide.wlm")
    chk("target", mj["target"] == "zf-c301")
    chk("native_entry_abi", mj["preflight"]["entry_abi"] == 2)
    chk("resident", mj["preflight"]["lifecycle_tier_name"] == "resident")
    chk("no_simd", mj["simd"] is False and mj["optional_simd"] is False)
    chk("optional_zero", mj["preflight"]["optional"] == 0)
    src = (Path(__file__).resolve().parent.parent / "src" / "fenestra_native.c").read_text(encoding="utf-8", errors="replace")
    # Patch constants / Zf addresses in source
    for addr in ["0x40e82d64", "0x40e81c44", "0x402dcfc0", "0x402b2be0", "0x402b2ab0",
                 "0x40e82fa0", "0x40e83000", "0x40e85aa4", "0x40e8733c", "0x40e7f8b0",
                 "0x0a03ca0c70", "0x15484000"]:
        chk("source_addr_" + addr, addr in src)
    # Disassembly scan
    objdump = find_tool("llvm-objdump")
    if objdump:
        p = subprocess.run([objdump, "-d", str(elf)], capture_output=True, text=True)
        dis = p.stdout
        bad = len(re.findall(r"\b(?:fmov|fmul|fadd|fsub|fdiv|scvtf|fcvtzs|fcvt|ldr\s+[sdq]\d|str\s+[sdq]\d|\bv\d+\.)", dis))
        chk("no_fp_simd_instructions", bad == 0, f"matches={bad}")
        for sym in ["<vrg_gate_enq>", "<vrg_gate_smp>", "<vrg_gate_blank>",
                    "<vrg_gate_stop>", "<vrg_gate_begin>", "<vrg_stock_stop>",
                    "<vrg_h_enq>", "<vrg_h_smp>", "<vrg_h_blank>", "<vrg_h_stop>", "<vrg_h_begin>"]:
            chk("symbol_" + sym.strip("<>"), sym in dis)
        chk("no_simd_regs_in_handlers", not re.search(r"<vrg_h_(?:enq|smp|blank|stop|begin)>:[^<]*?\bv\d+", dis, re.S))
        res["disassembly_bytes"] = len(dis)
    else:
        chk("objdump_available", False, "llvm-objdump missing")
    nm = find_tool("llvm-nm")
    if nm:
        p = subprocess.run([nm, "-u", str(elf)], capture_output=True, text=True)
        und = [x for x in p.stdout.splitlines() if x.strip()]
        chk("no_undefined_symbols", len(und) == 0, und[:10])
    res["wlm_sha256"] = wlm_sha
    res["wlm_bytes"] = wlm.stat().st_size
    out = a.out or (b / "offline-verification.json")
    out.write_text(json.dumps(res, indent=2) + "\n", encoding="utf-8")
    print(("PASS " if res["pass"] else "FAIL ") + str(out))
    for c in res["checks"]:
        if not c["ok"]: print("  FAIL", c["name"], c["detail"])
    return 0 if res["pass"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
