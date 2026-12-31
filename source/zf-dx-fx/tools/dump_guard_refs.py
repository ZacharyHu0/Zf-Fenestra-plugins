#!/usr/bin/env python3
"""Dump Zf C3.01 EG pseudocode references to the DX attribute / exemption keys.

Read-only query against the shared Ghidra search index (sqlite, mode=ro).
Usage: python dump_guard_refs.py --sqlite <eg-search-*.sqlite> --out <json>
"""
from __future__ import annotations

import argparse
import json
import sqlite3
from pathlib import Path

ATTR = "0x4002b0c"
EXEMPT = "0x4002b13"
KEY_FUNCS = ["410a1d54", "40fd93d0", "40fdbc88", "40ee8958", "40fd943c", "40865248", "40e89f84"]


def snippets(text: str, needle: str, before: int = 220, after: int = 340, limit: int = 2):
    out = []
    start = 0
    while len(out) < limit:
        i = text.find(needle, start)
        if i < 0:
            break
        out.append(" ".join(text[max(0, i - before): i + len(needle) + after].split()))
        start = i + len(needle)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sqlite", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()
    db = sqlite3.connect("file:" + str(args.sqlite) + "?mode=ro", uri=True)
    result = {"keys": {"dx_attr": ATTR, "dx_exempt": EXEMPT}, "getter_chain": {}, "guard_funcs": {}}
    for entry in KEY_FUNCS:
        row = db.execute("select c_text from functions where entry=?", (entry,)).fetchone()
        result["getter_chain"][entry] = {
            "present": bool(row and row[0]),
            "c_sha256": db.execute("select c_sha256 from functions where entry=?", (entry,)).fetchone()[0],
            "snippet": " ".join(row[0].split())[:900] if row and row[0] else "",
        }
    rows = db.execute(
        "select entry, c_text from functions where c_text like ? or c_text like ? order by entry",
        ("%" + ATTR + "%", "%" + EXEMPT + "%"),
    ).fetchall()
    for entry, text in rows:
        t = text.replace("\r", " ").replace("\n", " ")
        result["guard_funcs"][entry] = {
            "attr_refs": t.count(ATTR),
            "exempt_refs": t.count(EXEMPT),
            "attr_snippets": snippets(t, ATTR, limit=2) if ATTR in t else [],
            "exempt_snippets": snippets(t, EXEMPT, limit=2) if EXEMPT in t else [],
        }
    result["counts"] = {"functions": len(rows),
                        "both": sum(1 for v in result["guard_funcs"].values() if v["attr_refs"] and v["exempt_refs"])}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result["counts"]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
