#!/usr/bin/env python3
"""Vendor the compiled subset of YCX81/z8-extended modules/ai-af verbatim.

Usage:
  python vendor_upstream.py --z8-extended <checkout> [--check]

Layout under src/z8core/ mirrors upstream paths:
  modules/ai-af/<rel>                 -> src/z8core/ai-af/<rel>
  modules/face-priority/<rel>         -> src/z8core/face-priority/<rel>
  modules/usb-diag/el1/<name>         -> src/z8core/usb-diag/el1/<name>
  core/include/<name>                 -> src/core/include/<name>   (relative include from z8_c2_hd.h)

Only the translation units compiled by this port and the headers they include
are vendored. The Z8 ROM-hook trampolines (.S), Z8 hook entry glue and the v1
SubjectPolicy file are intentionally NOT vendored (they are bound to Nikon Z8
C3.11/C4.71 addresses and must not be used on Zf C3.01).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
DEST = PLUGIN / "src" / "z8core"
EVIDENCE = PLUGIN / "evidence" / "upstream-provenance.json"

UPSTREAM_REPO = "https://github.com/YCX81/z8-extended"
UPSTREAM_COMMIT = "6cd9846e854aca7760653dfca06279d20bd9af1d"
UPSTREAM_LICENSE = "GPL-3.0-only"
FENESTRA_REPO = "https://github.com/ZacharyHu0/Fenestra"
FENESTRA_TAG = "v1.0.0-zf-c301"
FENESTRA_COMMIT = "be60ed0cbd80f2053021be73543f084c648e437e"

# 13 scalar C translation units + 2 NEON (--simd-source) units.
SOURCES = [
    "modules/ai-af/z8_subject_policy_v2.c",
    "modules/ai-af/z8_hook_b1_af_roi.c",
    "modules/ai-af/z8_cv_thresh.c",
    "modules/ai-af/z8_face_geom_v2.c",
    "modules/ai-af/z8_facenp_runtime.c",
    "modules/ai-af/z8_hd_crop.c",
    "modules/ai-af/z8_c2_hd.c",
    "modules/ai-af/z8_ai_async_loader.c",
    "modules/ai-af/z8_route_b_loader.c",
    "modules/ai-af/z8_ipu_oneshot_snap.c",
    "modules/ai-af/z8_allinone_probe.c",
    "modules/ai-af/m1/z8_m1_u384_arm64.c",
    "modules/ai-af/m1/z8_auto_hd_decode.c",
    "modules/ai-af/z8_facenp_neon.c",
    "modules/ai-af/z8_hd_crop_neon.c",
]

# Headers these units include (clang -H dependency scan, 2026-12-31).
HEADERS = [
    "modules/ai-af/include/z8_async_af_telem.h",
    "modules/ai-af/include/z8_subject_select_abi.h",
    "modules/ai-af/m1/z8_auto_hd_decode.h",
    "modules/ai-af/m1/z8_m1_u384_arm64.h",
    "modules/ai-af/m1/z8_m1_u384_slot36_abi.h",
    "modules/ai-af/z8_af_b1_abi.h",
    "modules/ai-af/z8_ai_async_loader.h",
    "modules/ai-af/z8_ai_hub_abi.h",
    "modules/ai-af/z8_ai_res_guard.h",
    "modules/ai-af/z8_allinone_probe.h",
    "modules/ai-af/z8_c2_hd.h",
    "modules/ai-af/z8_cv_thresh_abi.h",
    "modules/ai-af/z8_face_geom_v2.h",
    "modules/ai-af/z8_facenp_abi.h",
    "modules/ai-af/z8_facenp_runtime.h",
    "modules/ai-af/z8_hd_crop.h",
    "modules/ai-af/z8_ipu_oneshot_snap.h",
    "modules/ai-af/z8_l2_ring_trace_abi.h",
    "modules/ai-af/z8_route_b_loader.h",
    "modules/ai-af/z8_subject_policy_abi.h",
    "modules/ai-af/z8_subject_policy_v2_abi.h",
    "core/include/z8_af_photo_layout.h",
    "core/include/z8_ai_ui_abi.h",
    "core/include/z8_bird_af.h",
    "core/include/z8_nf_shared.h",
    "modules/face-priority/include/z8_faceprio_abi.h",
    "modules/face-priority/integration/z8_face_c2_zoom.h",
    "modules/face-priority/reid_engine/z8_reid_types.h",
    "modules/face-priority/xm6_neupro/z8_xm6_reid_abi.h",
    "modules/usb-diag/el1/z8_nf_ptp.h",
]


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def local_rel(upstream_rel: str) -> str:
    if upstream_rel.startswith("modules/ai-af/"):
        return "src/z8core/ai-af/" + upstream_rel[len("modules/ai-af/"):]
    if upstream_rel.startswith("modules/face-priority/"):
        return "src/z8core/face-priority/" + upstream_rel[len("modules/face-priority/"):]
    if upstream_rel.startswith("modules/usb-diag/el1/"):
        return "src/z8core/usb-diag/el1/" + upstream_rel[len("modules/usb-diag/el1/"):]
    if upstream_rel.startswith("core/include/"):
        # z8_c2_hd.h includes "../../core/include/z8_af_photo_layout.h", so the
        # relative path must resolve from src/z8core/ai-af/ to src/core/include/.
        return "src/core/include/" + upstream_rel[len("core/include/"):]
    raise SystemExit(f"unexpected upstream path: {upstream_rel}")


def git_ok(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--z8-extended", required=True, type=Path)
    ap.add_argument("--check", action="store_true",
                    help="verify local vendored files against upstream without copying")
    args = ap.parse_args(argv)

    src = args.z8_extended.resolve()
    if not (src / "modules" / "ai-af" / "registry.json").exists() and not (src / "modules" / "registry.json").exists():
        ap.error(f"not a z8-extended checkout: {src}")
    head = git_ok(src, "rev-parse", "HEAD")
    if head != UPSTREAM_COMMIT:
        ap.error(f"z8-extended HEAD {head} != pinned {UPSTREAM_COMMIT}")
    dirty = git_ok(src, "status", "--porcelain", "--", "modules/ai-af", "core/include",
                  "modules/face-priority", "modules/usb-diag/el1")
    if dirty:
        ap.error(f"z8-extended checkout not clean for vendored paths:\n{dirty}")

    rels = SOURCES + HEADERS
    files = []
    for rel in rels:
        upstream = src / rel
        if not upstream.is_file():
            ap.error(f"missing upstream file: {rel}")
        dst = PLUGIN / local_rel(rel)
        digest = sha256(upstream)
        if args.check:
            if not dst.is_file() or sha256(dst) != digest:
                ap.error(f"mismatch for {dst}")
        else:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(upstream, dst)
        if sha256(PLUGIN / local_rel(rel)) != digest:
            ap.error(f"post-copy hash mismatch: {rel}")
        files.append({
            "upstream": rel,
            "local": local_rel(rel),
            "bytes": upstream.stat().st_size,
            "sha256": digest,
            "role": "compiled_source" if rel in SOURCES else "header",
        })

    receipt = {
        "schema": "zf-ai-af-upstream-provenance/v1",
        "z8_extended": {"repo": UPSTREAM_REPO, "commit": UPSTREAM_COMMIT, "license": UPSTREAM_LICENSE},
        "fenestra": {"repo": FENESTRA_REPO, "tag": FENESTRA_TAG, "commit": FENESTRA_COMMIT},
        "note": "Every file under src/z8core is a byte-identical copy of the upstream file listed below. "
                "Z8 ROM-hook trampolines (.S), Z8 hook glue and v1 SubjectPolicy are not vendored.",
        "excluded_upstream_ai_af_files": [
            "modules/ai-af/z8_subject_policy.c",
            "modules/ai-af/z8_cv_thresh_trampoline.S",
            "modules/ai-af/z8_hook_b1_trampoline.S",
            "modules/ai-af/z8_ipu_dir_lock.S",
            "modules/ai-af/z8_ipu_snap_trampoline.S",
            "modules/ai-af/z8_facenp_v2_abi.h",
        ],
        "files": files,
    }
    if not args.check:
        EVIDENCE.parent.mkdir(parents=True, exist_ok=True)
        EVIDENCE.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS vendored {len(files)} files ({len(SOURCES)} sources, {len(HEADERS)} headers); commit {head[:12]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
