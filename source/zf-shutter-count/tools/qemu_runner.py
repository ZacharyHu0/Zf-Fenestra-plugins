#!/usr/bin/env python3
"""Run a Fenestra v1.0 Zf card-boot QEMU test with the native v4 zf-shutter module."""
import argparse, hashlib, json, shutil, struct, subprocess, sys, time, zlib
from pathlib import Path

WS = Path('/mnt/c/Users/Hao/Documents/ChatGPT/nikon firmware')
QEMU = '/home/zihao/zf-qemu/.cache/build-evf/qemu-system-aarch64'
QEMU_IMG = '/home/zihao/zf-qemu/.cache/build-evf/qemu-img'
sys.path.insert(0, str(WS / 'devtools' / 'zf-port'))
sys.path.insert(0, str(WS / 'devtools' / 'zf-qemu'))
sys.path.insert(0, str(WS / 'devtools' / 'zf-qemu' / 'experiments' / 'general-verify'))
from filter_exfat_card import create
from verify_fenestra_sysctl import qmp
from provision import Rsp

IDENTITY = 60301
HEAP_BASE = 0xa17200000
HEAP_BYTES = 0x200000
FIELD_NAMES = ['total', 'mech', 'total_ok', 'mech_ok', 'ui_pending', 'ui_error']


def startup_slot(desired, gen=1):
    b = bytearray(64); b[0:8] = b'FXCONF1\0'
    struct.pack_into('<III', b, 8, IDENTITY, gen, desired)
    struct.pack_into('<I', b, 60, zlib.crc32(bytes(b[:60])) & 0xffffffff)
    return bytes(b)


def elf_symbols(elf_path):
    d = Path(elf_path).read_bytes()
    e_shoff = struct.unpack_from('<Q', d, 0x28)[0]
    e_shentsize, e_shnum = struct.unpack_from('<HH', d, 0x3a)
    secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        name, typ, flags, addr, offset, size, link, info, align, entsize = struct.unpack_from('<IIQQQQIIQQ', d, off)
        secs.append(dict(typ=typ, offset=offset, size=size, link=link, entsize=entsize))
    syms = {}
    for s in secs:
        if s['typ'] != 2: continue
        strtab = secs[s['link']]
        for j in range(s['size'] // s['entsize']):
            off = s['offset'] + j * s['entsize']
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from('<IBBHQQ', d, off)
            end = d.find(b'\0', strtab['offset'] + st_name)
            name = d[strtab['offset'] + st_name:end].decode('latin1')
            if name:
                syms[name] = (st_value, st_size)
    return d, syms


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--name', default='t1')
    ap.add_argument('--seconds', type=float, default=30.0)
    ap.add_argument('--desired', type=int, default=3)
    ap.add_argument('--module', default=str(WS / 'plugin/zf-shutter-count/build/zf-shutter-count/zf-shutter-count.wlm'))
    ap.add_argument('--no-module', action='store_true')
    ap.add_argument('--actions', default=None, help='comma list: menu|ok|left|right|up|down|wait:S|shot:name')
    a = ap.parse_args()

    rt = WS / 'tmp/zf-shutter-qemu/runtime'
    run = WS / 'tmp/zf-shutter-qemu' / ('run-' + a.name)
    if run.exists(): shutil.rmtree(run)
    run.mkdir(parents=True)
    card_dir = Path('/home/zihao/zf-runs') / ('shutter-qemu-' + a.name)
    if card_dir.exists(): shutil.rmtree(card_dir)
    card_dir.mkdir(parents=True)
    card = card_dir / 'card.raw'
    socks = card_dir / 'sockets'; socks.mkdir()

    files = {'BOOT.BIN': (rt / 'BOOT.BIN').read_bytes(), 'S_6891ED.0': startup_slot(a.desired, 1)}
    extra = {'FENESTRA/PORTS/P_6891ED.BIN': (rt / 'P_6891ED.BIN').read_bytes()}
    if not a.no_module:
        files[Path(a.module).name] = Path(a.module).read_bytes()
    create(card, files, extra)

    cmd = list(json.loads((rt / 'command-template.json').read_text()))
    cmd[0] = QEMU
    for i, x in enumerate(cmd):
        if x == '-bios': cmd[i + 1] = str(rt / 'bios.eg.bin')
        elif x == '-serial': cmd[i + 1] = 'file:' + str(card_dir / 'serial.log')
        elif x == '-qmp': cmd[i + 1] = f'unix:{socks / "qmp.sock"},server=on,wait=off'
        elif x == '-gdb': cmd[i + 1] = f'unix:{socks / "gdb.sock"},server=on,wait=off'
        elif x == '-drive':
            parts = cmd[i + 1].split(',')
            fields = dict(p.split('=', 1) for p in parts)
            if fields['id'] in ('zf-sd', 'zf-microsd'):
                layer = run / (fields['id'] + '.qcow2')
                subprocess.run([QEMU_IMG, 'create', '-f', 'qcow2', '-F', 'raw', '-b', str(card), str(layer)],
                               check=True, capture_output=True)
                cmd[i + 1] = ','.join(('file=' + str(layer)) if p.startswith('file=') else p for p in parts)
    (run / 'command.json').write_text(json.dumps({'command': cmd, 'card': str(card)}, indent=2))
    log = (card_dir / 'qemu.log').open('wb')
    proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
    report = {'name': a.name, 'qemu': QEMU,
              'module': None if a.no_module else a.module,
              'module_sha256': None if a.no_module else hashlib.sha256(Path(a.module).read_bytes()).hexdigest(),
              'desired': a.desired}
    try:
        for _ in range(600):
            if (socks / 'qmp.sock').exists() and (socks / 'gdb.sock').exists(): break
            time.sleep(0.05)
        if proc.poll() is not None:
            report['error'] = f'qemu exited early rc={proc.returncode}'
        else:
            r = Rsp(socks / 'gdb.sock')
            r.cmd('qSupported:multiprocess+')
            r.cmd('?')
            qmp(socks / 'qmp.sock', 'cont')
            time.sleep(a.seconds)
            if a.actions:
                shots = []
                def shot(tag):
                    fn = card_dir / (tag + '.ppm')
                    qmp(socks / 'qmp.sock', 'screendump', {'filename': str(fn)})
                    shutil.copyfile(fn, run / (tag + '.ppm'))
                    shots.append(tag)
                for act in a.actions.split(','):
                    act = act.strip()
                    if not act: continue
                    if act.startswith('wait:'):
                        time.sleep(float(act[5:])); continue
                    if act.startswith('shot:'):
                        shot(act[5:]); continue
                    if act == 'menu':
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-menu', 'value': True})
                        time.sleep(1.0)
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-menu', 'value': False})
                        time.sleep(1.5); continue
                    if act in ('left', 'right', 'up', 'down'):
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-navigation', 'value': act})
                        time.sleep(0.25)
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-navigation', 'value': 'none'})
                        time.sleep(0.8); continue
                    if act == 'ok':
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-button', 'value': 'ok'})
                        time.sleep(0.25)
                        qmp(socks / 'qmp.sock', 'qom-set', {'path': '/machine', 'property': 'mcu-button', 'value': 'none'})
                        time.sleep(1.0); continue
                    if act.startswith('poke:'):
                        addr_s, hex_s = act[5:].split('=')
                        addr = int(addr_s, 16); data = bytes.fromhex(hex_s)
                        qmp(socks / 'qmp.sock', 'stop')
                        reply0 = r.cmd('qfThreadInfo'); gthreads = []
                        while reply0.startswith('m'):
                            gthreads.extend(reply0[1:].split(',')); reply0 = r.cmd('qsThreadInfo')
                        r.cmd('Hg' + gthreads[0])
                        preply = r.cmd(f'M{addr:x},{len(data):x}:{data.hex()}')
                        report.setdefault('pokes', []).append({'addr': hex(addr), 'data': data.hex(), 'reply': preply})
                        qmp(socks / 'qmp.sock', 'cont')
                        time.sleep(0.3); continue
                    raise SystemExit('unknown action: ' + act)
                report['shots'] = shots
            qmp(socks / 'qmp.sock', 'stop')
            qmp(socks / 'qmp.sock', 'screendump', {'filename': str(card_dir / 'screen.ppm')})
            threads = []
            reply = r.cmd('qfThreadInfo')
            while reply.startswith('m'):
                threads.extend(reply[1:].split(',')); reply = r.cmd('qsThreadInfo')
            report['threads'] = threads
            if not a.no_module:
                try:
                    elf, syms = elf_symbols(Path(a.module).with_name('module.elf'))
                    marker = b'zf shutter count'
                    moff = elf.find(marker)
                    state = None
                    for t in threads:
                        try:
                            if r.cmd('Hg' + t) != 'OK': continue
                        except Exception:
                            continue
                        try:
                            heap = r.memory(HEAP_BASE, HEAP_BYTES)
                        except Exception as e:
                            continue
                        pos = heap.find(marker)
                        base = 0
                        while pos >= 0:
                            cand = HEAP_BASE + pos - moff
                            try:
                                if cand >= HEAP_BASE and r.memory(cand, 16) == elf[:16]:
                                    base = cand; break
                            except Exception:
                                pass
                            pos = heap.find(marker, pos + 1)
                        if not base:
                            report['base_check'] = 'no ELF header match for title marker'
                            continue
                        st = {'thread': t, 'module_base': hex(base)}
                        vals = {}
                        for name, (val, size) in syms.items():
                            if name.startswith('g_state.'):
                                idx = int(name.split('.')[1])
                                raw = r.memory(base + val, size)
                                vals[FIELD_NAMES[idx] if idx < len(FIELD_NAMES) else name] = struct.unpack('<I', raw.ljust(4, b'\0')[:4])[0]
                        st['fields'] = vals
                        ctrl = r.memory(base + syms['g_ctrl'][0], syms['g_ctrl'][1])
                        st['ctrl_title'] = ctrl[8 + 128:8 + 128 + 24].split(b'\0')[0].decode('latin1', 'replace')
                        # row 2 (id=2) label/text inside the last published control snapshot is core-owned; read g_ctrl scratch only
                        st['g_ctrl_id'] = struct.unpack_from('<I', ctrl, 8)[0]
                        state = st
                        break
                    report['state'] = state
                except Exception as e:
                    report['state_error'] = repr(e)
    finally:
        try: qmp(socks / 'qmp.sock', 'quit')
        except Exception: pass
        try: proc.wait(timeout=10)
        except Exception: proc.kill()
        log.close()
        for f in ('serial.log', 'qemu.log', 'screen.ppm'):
            if (card_dir / f).exists(): shutil.copyfile(card_dir / f, run / f)
        (run / 'report.json').write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
