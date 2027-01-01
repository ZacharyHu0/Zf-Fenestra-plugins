#!/usr/bin/env python3
"""Verify the Zf C3.01 commit-hook localization against the stock EG bytes.

Checks:
  1. Stock EG identity: full sha256 0b536313...89f8, first 79,144,341 B sha256
     6891edd2...fe08 (matches targets/zf-c301.json module_identity).
  2. Page 0x40FBE000 of stock EG contains the exact FUN_40fbe668 prologue words
     compiled into src/zf_bridge.h, and 0x40FBE678 holds the resume instruction.
  3. Both BL call sites (0x40FB0EE4, 0x40FB11FC) decode to 0x40FBE668.
  4. The link84-gate EG page 0x40FBE000 is byte-identical to stock (if present).
  5. Fenestra v1.0 zf-c301 core hooks do not occupy page 0x40FBE000.
  6. MMU-walk helper 0x40172608 and TLB flush helper 0x4016F1D0 bytes recorded.

Usage:
  python verify_zf_hook.py --fenestra-src <v1 checkout> --out <json>
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
SRC = PLUGIN / "src"
STOCK_EG = Path("build/qemu-inputs-20261117/eg-original.bin")
LINK84_GATE = Path("firmware/fenestra/Zf-C3.01/link84/stable-eg-20261120/eg-link84-gate.bin")
EG_BASE = 0x40160000
PAGE_VA = 0x40FBE000
COMMIT_VA = 0x40FBE668
RESUME_VA = 0x40FBE678
L4_PAGE_VA = 0x40E00000
L4_HOOK_VA = 0x40E00D2C
L4_RESUME_VA = 0x40E00D3C
CALL_SITES = [0x40FB0EE4, 0x40FB11FC]
HELPERS = {"mmu_walk": 0x40172608, "tlb_flush": 0x4016F1D0}
B1_HELPERS = {
    "af_packet_packer": 0x410C3034,
    "af_entry_packer": 0x410C63B8,
    "ss_dispatcher": 0x40FF79EC,
    "af_packet_copy": 0x410D0E90,
}
B1_MACRO_EXPECT = {
    "ZF_SS_MSG_SLOT_VA": 0x0A04A06D50,
    "ZF_SS_DISPATCH_STOCK": 0x40FF79EC,
    "ZF_MSG_AF_TARGETS": 0x04140002,
    "ZF_AF_TARGETS_PACKER_VA": 0x410C3034,
}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_u32(data: bytes, va: int) -> int:
    off = va - EG_BASE
    return struct.unpack_from("<I", data, off)[0]


def bl_target(site_va: int, word: int) -> int:
    imm26 = word & 0x03FFFFFF
    if imm26 & 0x02000000:
        imm26 -= 0x04000000
    return site_va + (imm26 << 2)


def parse_macros(text: str) -> dict:
    out = {}
    for name in ("ZF_BRIDGE_PAGE_VA", "ZF_BRIDGE_COMMIT_VA", "ZF_BRIDGE_COMMIT_OFF",
                 "ZF_BRIDGE_COMMIT_RESUME", "ZF_BRIDGE_PROLOGUE_W0", "ZF_BRIDGE_PROLOGUE_W1",
                 "ZF_BRIDGE_PROLOGUE_W2", "ZF_BRIDGE_PROLOGUE_W3",
                 "ZF_SS_MSG_SLOT_VA", "ZF_SS_DISPATCH_STOCK", "ZF_MSG_AF_TARGETS",
                 "ZF_AF_TARGETS_PACKER_VA",
                 "ZF_L4_PAGE_VA", "ZF_L4_HOOK_VA", "ZF_L4_HOOK_OFF", "ZF_L4_RESUME_VA",
                 "ZF_L4_COPY_MOV_W", "ZF_L4_COPY_BL_W", "ZF_L4_HOOK_W0", "ZF_L4_HOOK_W1",
                 "ZF_L4_HOOK_W2", "ZF_L4_HOOK_W3", "ZF_L4_RESUME_WORD"):
        m = re.search(r"^#define\s+" + name + r"\s+.*?(0x[0-9A-Fa-f]+)", text, re.M)
        out[name] = int(m.group(1), 16) if m else None
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fenestra-src", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--stock-eg", type=Path, default=STOCK_EG)
    args = ap.parse_args(argv)
    stock = args.stock_eg.read_bytes()
    result = {"schema": "zf-ai-af-hook-localization/v2", "checks": {}, "failures": []}

    def check(name, ok, detail=None):
        result["checks"][name] = {"ok": bool(ok)}
        if detail is not None:
            result["checks"][name]["detail"] = detail
        if not ok:
            result["failures"].append(name)

    # 1. stock identity
    full_sha = sha256(stock)
    app_sha = sha256(stock[:79144341])
    result["stock_eg"] = {"path": str(args.stock_eg).replace("\\", "/"), "bytes": len(stock),
                          "sha256": full_sha, "first_79144341_sha256": app_sha}
    check("stock_identity",
          len(stock) == 79144343 and
          full_sha == "0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8" and
          app_sha == "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08",
          result["stock_eg"])

    # 2. prologue words + macro match
    off = PAGE_VA - EG_BASE
    page = stock[off:off + 4096]
    words = [struct.unpack_from("<I", page, (COMMIT_VA - PAGE_VA) + 4 * i)[0] for i in range(4)]
    resume_word = struct.unpack_from("<I", page, (RESUME_VA - PAGE_VA))[0]
    macros = parse_macros((SRC / "zf_bridge.h").read_text(encoding="utf-8"))
    result["prologue"] = {"words": [hex(w) for w in words], "resume_word": hex(resume_word),
                          "macros": {k: (hex(v) if v is not None else None) for k, v in macros.items()}}
    check("prologue_matches_header",
          words == [0xD101C3FF, 0xA9016FFC, 0xA90267FA, 0xA9035FF8] and
          resume_word == 0xA90457F6 and
          macros["ZF_BRIDGE_PAGE_VA"] == PAGE_VA and
          macros["ZF_BRIDGE_COMMIT_VA"] == COMMIT_VA and
          macros["ZF_BRIDGE_COMMIT_OFF"] == COMMIT_VA - PAGE_VA and
          macros["ZF_BRIDGE_COMMIT_RESUME"] == RESUME_VA and
          [macros["ZF_BRIDGE_PROLOGUE_W0"], macros["ZF_BRIDGE_PROLOGUE_W1"],
           macros["ZF_BRIDGE_PROLOGUE_W2"], macros["ZF_BRIDGE_PROLOGUE_W3"]] == words,
          result["prologue"])

    # 2b. L4 copy-stage words at 0x40E00D24..0x40E00D3C + macro match
    l4_words = [read_u32(stock, (L4_HOOK_VA - 8) + 4 * i) for i in range(7)]
    l4_expect = [0x52856D02, 0x9410F216, 0x52800A82, 0xAA1603E0,
                 0xAA1403E1, 0x9410F212, 0xD28B2F08]
    l4_off = L4_PAGE_VA - EG_BASE
    l4_page = stock[l4_off:l4_off + 4096]
    result["l4_copy_stage"] = {
        "page_va": hex(L4_PAGE_VA), "hook_va": hex(L4_HOOK_VA),
        "resume_va": hex(L4_RESUME_VA),
        "words_40e00d24_to_40e00d3c": [hex(w) for w in l4_words],
        "expected_words": [hex(w) for w in l4_expect],
        "macros": {k: (hex(v) if v is not None else None) for k, v in macros.items()
                   if k.startswith("ZF_L4_")},
    }
    check("l4_stage_matches_header",
          l4_words == l4_expect and
          macros["ZF_L4_PAGE_VA"] == L4_PAGE_VA and
          macros["ZF_L4_HOOK_VA"] == L4_HOOK_VA and
          macros["ZF_L4_HOOK_OFF"] == L4_HOOK_VA - L4_PAGE_VA and
          macros["ZF_L4_RESUME_VA"] == L4_RESUME_VA and
          [macros["ZF_L4_COPY_MOV_W"], macros["ZF_L4_COPY_BL_W"],
           macros["ZF_L4_HOOK_W0"], macros["ZF_L4_HOOK_W1"],
           macros["ZF_L4_HOOK_W2"], macros["ZF_L4_HOOK_W3"],
           macros["ZF_L4_RESUME_WORD"]] == l4_words,
          result["l4_copy_stage"])

    # 3. call sites decode to commit function
    calls = []
    for site in CALL_SITES:
        word = read_u32(stock, site)
        calls.append({"site": hex(site), "word": hex(word), "target": hex(bl_target(site, word))})
    result["call_sites"] = calls
    check("call_sites_target_commit", all(c["target"] == hex(COMMIT_VA) for c in calls), calls)

    # 4. link84-gate page identical (optional local file)
    if LINK84_GATE.is_file():
        lk = LINK84_GATE.read_bytes()
        lk_page = lk[off:off + 4096]
        same = lk_page == page
        l4_same = lk[l4_off:l4_off + 4096] == l4_page
        result["link84_gate_page"] = {"identical_to_stock": same,
                                      "page_sha256": sha256(lk_page),
                                      "l4_page_40e00000_identical_to_stock": l4_same}
        check("link84_page_identical", same, result["link84_gate_page"])
    else:
        result["link84_gate_page"] = {"present": False}

    # 5. Fenestra core hook collision check
    sys.path.insert(0, str(args.fenestra_src.resolve() / "host"))
    try:
        import build_port_core as bpc  # type: ignore
        hooks = bpc.standard_core_hooks("zf-c301")
        hit = sorted(hex(a) for a in hooks if PAGE_VA <= a < PAGE_VA + 4096)
        hit_l4 = sorted(hex(a) for a in hooks if L4_PAGE_VA <= a < L4_PAGE_VA + 4096)
        result["fenestra_core_hooks"] = {
            "count": len(hooks),
            "in_page_40fbe000": hit,
            "in_page_40e00000": hit_l4,
        }
        check("no_core_hook_page_collision", not hit and not hit_l4,
              result["fenestra_core_hooks"])
    except Exception as exc:  # pragma: no cover
        result["fenestra_core_hooks"] = {"error": repr(exc)}
        check("no_core_hook_page_collision", False, repr(exc))

    # 6. MMU helpers bytes
    result["mmu_helpers"] = {}
    for name, va in HELPERS.items():
        b = stock[va - EG_BASE:va - EG_BASE + 16]
        result["mmu_helpers"][name] = {"va": hex(va), "bytes": b.hex()}
    check("mmu_helpers_present",
          all(len(h["bytes"]) >= 8 and int(h["bytes"], 16) != 0 for h in result["mmu_helpers"].values()),
          result["mmu_helpers"])

    # 7. Hook B1 localization bytes/macros
    result["b1_helpers"] = {}
    for name, va in B1_HELPERS.items():
        b = stock[va - EG_BASE:va - EG_BASE + 16]
        result["b1_helpers"][name] = {"va": hex(va), "bytes": b.hex()}
    macro_b1 = {k: macros.get(k) for k in B1_MACRO_EXPECT}
    result["b1_macros"] = {k: (hex(v) if v is not None else None) for k, v in macro_b1.items()}
    check("b1_helpers_present",
          all(len(h["bytes"]) >= 8 and int(h["bytes"], 16) != 0 for h in result["b1_helpers"].values()),
          result["b1_helpers"])
    check("b1_macros_match", macro_b1 == B1_MACRO_EXPECT,
          {"parsed": result["b1_macros"], "expected": {k: hex(v) for k, v in B1_MACRO_EXPECT.items()}})

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    if result["failures"]:
        print("FAIL", ", ".join(result["failures"]))
        return 1
    print("PASS hook localization verified: prologue", [hex(w) for w in words],
          "call sites", [c["site"] + "->" + c["target"] for c in calls])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
