#!/usr/bin/env python3
"""Assemble a zf-vpmods deliverable directory (card files + evidence + docs).

v2.4+: parameterised by --version / --build-dir; copies the *generated* assets headers,
module and evidence from build/<build-dir>, and copies the per-release README/RUNBOOK
from docs/release-<version>-{README,RUNBOOK}.md.  Verifies card-file hashes after copy.
"""
from __future__ import annotations
import argparse, hashlib, json, shutil
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parent
ROOT = PLUGIN.parents[1]
DEFAULT_VER = 'v2.4-20270101'
CARD_FILES = ['zfvpmods.wlm', 'zfvpmods-shared.nor', 'zfvpmods-video.nor', 'zfvpmods-photo.nor']

def sha256(p: Path) -> str:
    h = hashlib.sha256()
    with p.open('rb') as f:
        for c in iter(lambda: f.read(1 << 20), b''):
            h.update(c)
    return h.hexdigest()

def copy(src: Path, dst: Path):
    assert src.is_file(), src
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)

def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--version', default=DEFAULT_VER)
    ap.add_argument('--build-dir', type=Path, default=PLUGIN / 'build' / 'v2_4')
    ap.add_argument('--readme', type=Path, default=PLUGIN / 'docs' / 'release-v2.4-README.md')
    ap.add_argument('--runbook', type=Path, default=PLUGIN / 'docs' / 'release-v2.4-RUNBOOK.md')
    ap.add_argument('--out', type=Path, default=None)
    ap.add_argument('--overwrite', action='store_true')
    ap.add_argument('--version-summary', default='修复 bug 3：视频录制规格页卡死；另激活 26-shutter-sound 页补丁 0x40d6f01c；其余 4 个 bug 仍在；真机已验证 bug 3 修复')
    ap.add_argument('--status-summary', default='已交付（仅作测试用，用完请禁用）— 离线 PASS + QEMU v24vid PASS；2027-01-01 真机已验证 bug 3 修复；其余 4 个 bug 仍在；追加真机反馈：启用后关机再开机可能屏幕不亮/无反应、release-mode 卡死快门不拍照、3:2 Open Gate 切回照片黑屏；关闭插件后相机正常')
    a = ap.parse_args(argv)
    ver = a.version
    build = a.build_dir.resolve()
    out = (a.out or (PLUGIN / 'deliverables' / f'zf-vpmods-{ver}')).resolve()
    if out.exists():
        if not a.overwrite:
            raise SystemExit(f'output exists: {out}')
        shutil.rmtree(out)
    card = out / 'card' / 'FENESTRA'
    ev = out / 'evidence'
    srcs = {
        'zfvpmods.wlm': build / 'module' / 'zfvpmods.wlm',
        'zfvpmods-shared.nor': build / 'assets' / 'zfvpmods-shared.nor',
        'zfvpmods-video.nor': build / 'assets' / 'zfvpmods-video.nor',
        'zfvpmods-photo.nor': build / 'assets' / 'zfvpmods-photo.nor',
    }
    for name in CARD_FILES:
        copy(srcs[name], card / name)
    copy(a.readme, out / 'README.md')
    copy(a.runbook, out / 'RUNBOOK.md')
    # evidence (build-local receipts + qemu receipts + crash contrast log)
    ev_map = {
        'build_receipt.json': build / 'assets' / 'build_receipt.json',
        'verify_receipt.json': build / 'verify_receipt.json',
        'module_build_receipt.json': build / 'module' / 'build_receipt.json',
    }
    for dst, src in ev_map.items():
        if src.is_file():
            copy(src, ev / dst)
    for p in sorted((build / 'evidence').glob('*')):
        if p.is_file():
            copy(p, ev / p.name)
    crash = ROOT / 'tmp/v1mig/qemu/runs/v23vid/boot/serial.log'
    if crash.is_file():
        copy(crash, ev / 'v23vid-recording-spec-crash-serial.log')
    # hashes (verify after copy)
    rows = []
    for name in CARD_FILES:
        p = card / name
        h = sha256(p)
        assert h == sha256(srcs[name]), name
        rows.append((h, name, p.stat().st_size))
    (out / 'SHA256SUMS.txt').write_text(
        ''.join(f'{h} *card/FENESTRA/{n}\n' for h, n, _ in rows), encoding='utf-8', newline='\n')
    wlm_sha = [h for h, n, _ in rows if n == 'zfvpmods.wlm'][0]
    assets_receipt = json.loads((build / 'assets' / 'build_receipt.json').read_text(encoding='utf-8'))
    fnor = assets_receipt.get('fnor', {})
    shared_entries = fnor.get('shared', {}).get('entries')
    mod_receipt = build / 'module' / 'build_receipt.json'
    ui_ver = json.loads(mod_receipt.read_text(encoding='utf-8')).get('ui_version', '?') if mod_receipt.is_file() else '?'
    vlines = [
        f'zf-vpmods {ver}（{a.version_summary}）',
        '日期: 2027-01-01',
        f'状态: {a.status_summary}',
        f'卡文件（4 个全部要换；shared.nor 变更为 {shared_entries} 条，旧版 shared.nor 绝不可混用）:',
    ]
    label = {'zfvpmods.wlm': f'UI {ui_ver}', 'zfvpmods-shared.nor': f'{shared_entries} 条',
             'zfvpmods-video.nor': '未变', 'zfvpmods-photo.nor': '未变'}
    for h, n, b in rows:
        vlines.append(f'  {n:20s} sha256 {h}  ({b} B, {label[n]})')
    vlines += [
        '目标路径: A:\\FENESTRA\\{zfvpmods.wlm,zfvpmods-shared.nor,zfvpmods-video.nor,zfvpmods-photo.nor}',
        f'绝对路径: {out}',
    ]
    (out / 'VERSION.txt').write_text('\n'.join(vlines) + '\n', encoding='utf-8', newline='\n')
    print(json.dumps(dict(out=str(out), version=ver, files=[dict(name=n, sha256=h, bytes=b) for h, n, b in rows]),
                     indent=1, ensure_ascii=False))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
