#!/usr/bin/env python3
"""Literal probe of the local Zf C3.01 EG image for z8-extended ai-af names.

Read-only byte search. Absence of a literal does not prove a firmware function
is absent (model files live on the card; service names are referenced via
tables); the probe only records what the stable local Zf C3.01 EG rebuild
contains so the port report cites primary evidence.

Usage:
  python probe_zf_eg.py --eg <eg-link84-gate.bin> --out <json>
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

AI_AF_MODEL_LITERALS = [
    "PCNNP", "FACENP", "FACEMDL_A1A", "FACEA1A", "LAND5", "BODYNP",
    "FACE_C2", "M1U480", "QDATA_VEH", "QDATA_ANI", "SUBJPOL", "AFOPT", "FACEGAL",
]
ZF_SERVICE_LITERALS = [
    "SubjectSelectSer", "CvAlgorithmServi", "CvAlgorithm", "SubjectSelect",
    "CCvService", "AfLensQue", "FaceMap", "facemap", "FWEXT", "FENESTRA",
]

Z8_AI_AF_HOOKS = [
    ["0x40FEAEC0", "Hook A1 SubjectPolicy (BL 0x40FF8174)", "SubjectPolicy v2 / B1 depth"],
    ["0x410EDCDC", "Hook B1 AF-ROI optimizer", "Hook B1 AF-ROI / Wave 2 mailbox"],
    ["0x40FF033C", "CVT1 Stage 1 threshold hook", "CVT1 threshold engine"],
    ["0x40FF1194", "CVT1 Stage 2 threshold hook", "CVT1 threshold engine"],
    ["0x40FE86D0", "Route B pre-Slot-29 hook", "Route B NeuPro-S hot-loader"],
    ["0x40C9A05C", "IPU ready hook", "IPU model hot-loader"],
    ["0x40DFF990", "L4 copy hook", "Hook B1 L4 coast coordinator"],
    ["0x40C997BC", "IPU one-shot snapshot hook", "IPU snapshot probe"],
    ["0x40FEAE50", "Hook A0 (shared with face-priority)", "VIP wrapper"],
    ["0x410EDA58", "Hook A0b (shared with face-priority)", "VIP post-memcpy handoff"],
    ["0x40FEBC68", "Core 2 video gate (shared)", "Core 2 Slot 31/32 gating"],
    ["0x40FEBC88", "Core 2 video gate (shared)", "Core 2 Slot 31/32 gating"],
]


def _find_all(data: bytes, needle: bytes) -> list[int]:
    out = []
    pos = 0
    while True:
        i = data.find(needle, pos)
        if i < 0:
            return out
        out.append(i)
        pos = i + 1


def count_occurrences(data: bytes, needle: str) -> int:
    b = needle.encode("ascii")
    n = 0
    pos = 0
    while True:
        i = data.find(b, pos)
        if i < 0:
            return n
        n += 1
        pos = i + 1


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--eg", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args(argv)
    data = a.eg.read_bytes()
    receipt = {
        "schema": "zf-ai-af-eg-probe/v1",
        "eg_file": str(a.eg).replace("\\", "/"),
        "eg_bytes": len(data),
        "eg_sha256": hashlib.sha256(data).hexdigest(),
        "note": "Read-only ASCII literal byte search on the local stable link84 Zf C3.01 EG "
                "rebuild (same base as official C3.01). Absence of a literal does not prove "
                "a function is absent. ai-af model files are card files; Zf service names are "
                "referenced through service tables (not direct string xrefs).",
        "z8_ai_af_model_literals": {s: count_occurrences(data, s) for s in AI_AF_MODEL_LITERALS},
        "zf_service_literals": {s: count_occurrences(data, s) for s in ZF_SERVICE_LITERALS},
        "pcnnp_hit_file_offsets": [
            hex(i) for i in _find_all(data, b"PCNNP")
        ],
        "notes": [
            "PCNNP hits sit inside embedded PCNN model/resource blocks of the EG image "
            "(e.g. 0x1f10000, 0x2050000 ...), not on-card path strings; the ai-af card "
            "filenames FACE_C2 / M1U480 / PCNNP*.BIN have 0 literal hits.",
            "Zf service names (SubjectSelectSer/CvAlgorithmServi/AfLensQue) exist as literals; "
            "their dispatch tables/hook sites are NOT localized in this port (v1 installs no hook).",
        ],
        "z8_ai_af_hook_addresses_not_used": [
            {"address": h[0], "what": h[1], "feature": h[2]} for h in Z8_AI_AF_HOOKS
        ],
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"z8_ai_af_model_literals": receipt["z8_ai_af_model_literals"],
                      "zf_service_literals": receipt["zf_service_literals"]},
                     ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
