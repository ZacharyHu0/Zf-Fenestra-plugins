#!/usr/bin/env python3
"""Run a Fenestra v1.0 Zf card-boot QEMU test with zf-focal-length (WSL python3).

Adapted from tmp/battery-v4-qemu/run_qemu.py (same QEMU binary, card format,
QMP key injection and GDB memory reads). Card is a fresh raw exFAT image
copied from --card-in when given, and written back to --card-out so a second
boot can verify persisted preferences.

Run inside WSL:
  python3 /mnt/c/.../plugin/zf-focal-length/tools/qemu_run.py --name t1 --seconds 35
"""
import argparse, hashlib, json, shutil, struct, subprocess, sys, time, zlib
from pathlib import Path

WS = Path('/mnt/c/Users/Hao/Documents/ChatGPT/nikon firmware')
QEMU = '/home/zihao/zf-qemu/.cache/build-evf/qemu-system-aarch64'
RT = WS / 'tmp/battery-v4-qemu/runtime'          # Fenestra v1.0.0 card runtime (sha pinned in reports)
OUT = WS / 'plugin/zf-focal-length/evidence/qemu'
sys.path.insert(0, str(WS / 'devtools' / 'zf-port'))
sys.path.insert(0, str(WS / 'devtools' / 'zf-qemu' / 'experiments' / 'general-verify'))
from filter_exfat_card import create
from verify_fenestra_sysctl import qmp
from provision import Rsp

IDENTITY = 60301
SITE_ADDRS = [0x40428af4, 0x4044335c, 0x4044342c]
STOCK_WORDS = [0x394c6909, 0x54000401, 0x36080137]
REPL_WORDS = [0x15fb5d43, 0x15faf344, 0x15faf32f]
CAVE_VA = 0x48300000
STATE_VA = 0x48300800


def startup_slot(desired, gen=1):
    b = bytearray(64); b[0:8] = b'FXCONF1\0'
    struct.pack_into('<III', b, 8, IDENTITY, gen, desired)
    struct.pack_into('<I', b, 60, zlib.crc32(bytes(b[:60])) & 0xffffffff)
    return bytes(b)


def u32(b): return struct.unpack('<I', b)[0]
def u64(b): return struct.unpack('<Q', b)[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--name', default='t1')
    ap.add_argument('--seconds', type=float, default=35.0)
    ap.add_argument('--desired', type=int, default=3)
    ap.add_argument('--module', default=str(WS / 'plugin/zf-focal-length/build/zf-focal-length/zf-focal-length.wlm'))
    ap.add_argument('--no-module', action='store_true')
    ap.add_argument('--actions', default=None, help='comma list: menu|ok|left|right|up|down|wait:S|shot:name')
    ap.add_argument('--card-in', default=None)
    ap.add_argument('--card-out', default=None)
    ap.add_argument('--run-root', default=str(OUT))
    ap.add_argument('--lens', default=None, help='override zf-lens-settings=F:A in the machine options')
    a = ap.parse_args()

    run_root = Path(a.run_root)
    run = run_root / ('run-' + a.name)
    if run.exists(): shutil.rmtree(run)
    run.mkdir(parents=True)
    card_dir = Path('/home/zihao/zf-runs') / ('focal-qemu-' + a.name)
    if card_dir.exists(): shutil.rmtree(card_dir)
    card_dir.mkdir(parents=True)
    card = card_dir / 'card.raw'
    socks = card_dir / 'sockets'; socks.mkdir()
    if a.card_in:
        # reuse an existing raw card in place (no 4 GiB copy into the WSL scratch disk)
        card = Path(a.card_in)
    else:
        files = {'BOOT.BIN': (RT / 'BOOT.BIN').read_bytes(), 'S_6891ED.0': startup_slot(a.desired, 1)}
        extra = {'FENESTRA/PORTS/P_6891ED.BIN': (RT / 'P_6891ED.BIN').read_bytes()}
        if not a.no_module:
            files['zf-focal-length.wlm'] = Path(a.module).read_bytes()
        create(card, files, extra)

    cmd = list(json.loads((RT / 'command-template.json').read_text()))
    cmd[0] = QEMU
    for i, x in enumerate(cmd):
        if a.lens and 'zf-lens-settings=' in x:
            import re as _re
            cmd[i] = _re.sub(r'zf-lens-settings=[0-9]+:[0-9]+', 'zf-lens-settings=' + a.lens, x)
        if x == '-bios': cmd[i + 1] = str(RT / 'bios.eg.bin')
        elif x == '-serial': cmd[i + 1] = 'file:' + str(card_dir / 'serial.log')
        elif x == '-qmp': cmd[i + 1] = f'unix:{socks / "qmp.sock"},server=on,wait=off'
        elif x == '-gdb': cmd[i + 1] = f'unix:{socks / "gdb.sock"},server=on,wait=off'
        elif x == '-drive':
            parts = cmd[i + 1].split(',')
            fields = dict(p.split('=', 1) for p in parts)
            if fields['id'] in ('zf-sd', 'zf-microsd'):
                cmd[i + 1] = f'if=none,id={fields["id"]},format=raw,file={card}'
    (run / 'command.json').write_text(json.dumps({'command': cmd, 'card': str(card)}, indent=2))
    log = (card_dir / 'qemu.log').open('wb')
    proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
    report = {'name': a.name, 'qemu': QEMU, 'module': None if a.no_module else a.module,
              'module_sha256': None if a.no_module else hashlib.sha256(Path(a.module).read_bytes()).hexdigest(),
              'desired': a.desired}
    r = None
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
                    raise SystemExit('unknown action: ' + act)
                report['shots'] = shots
            # stop and sample memory
            qmp(socks / 'qmp.sock', 'stop')
            qmp(socks / 'qmp.sock', 'screendump', {'filename': str(card_dir / 'screen.ppm')})
            threads = []
            reply = r.cmd('qfThreadInfo')
            while reply.startswith('m'):
                threads.extend(reply[1:].split(',')); reply = r.cmd('qsThreadInfo')
            report['threads'] = threads
            selected = None
            for t in threads:
                try:
                    if r.cmd('Hg' + t) != 'OK': continue
                    data = r.memory(SITE_ADDRS[0], 4)
                    if len(data) == 4: selected = t; break
                except Exception:
                    pass
            report['selected_thread'] = selected
            reads = {}
            if selected:
                r.cmd('Hg' + selected)
                for i, addr in enumerate(SITE_ADDRS):
                    try:
                        w = u32(r.memory(addr, 4))
                        reads[f'site_{i}'] = {'addr': hex(addr), 'word': '0x%08x' % w,
                                              'stock': '0x%08x' % STOCK_WORDS[i],
                                              'expected': '0x%08x' % REPL_WORDS[i],
                                              'match': w == REPL_WORDS[i]}
                    except Exception as e:
                        reads[f'site_{i}'] = 'ERR ' + str(e)
                try:
                    cave = r.memory(CAVE_VA, 16)
                    reads['cave_head'] = cave.hex()
                except Exception as e:
                    reads['cave_head'] = 'ERR ' + str(e)
                try:
                    st = r.memory(STATE_VA, 60)
                    report['state_raw'] = st.hex()
                    report['state'] = {
                        'magic': '0x%08x' % u32(st[0:4]),
                        'enabled': u32(st[4:8]),
                        'last_signed': struct.unpack('<i', st[8:12])[0],
                        'a_calls': u32(st[12:16]),
                        'b_calls': u32(st[16:20]),
                        'c_calls': u32(st[20:24]),
                        'b_changes': u32(st[24:28]),
                        'stage': u32(st[28:32]),
                        'h_calls': u32(st[32:36]),
                        'err_stage': u32(st[36:40]),
                        'err_rc': u32(st[40:44]),
                        'progress': u32(st[44:48]),
                        'diag_attrs': hex(u32(st[48:52])),
                        'diag_pa_lo': hex(u32(st[52:56])),
                        'diag_pa_hi': hex(u32(st[56:60])),
                    }
                except Exception as e:
                    report['state_err'] = str(e)
                for label, addr, n in [
                    ('view_P', 0xa033749d0, 8), ('obj_Q', 0xa03401c20, 8),
                    ('lens_proto', 0xa046e6d1c, 4), ('focal_cache', 0xa0297ba84, 4),
                    ('G_31a', 0xa0341ccca, 1), ('G_58', 0xa0341ca08, 4),
                    ('G_17c', 0xa0341cb2c, 4), ('G_57', 0xa0341ca07, 1),
                    ('cell_e20', 0xa03e4e120, 4),
                ]:
                    try:
                        d = r.memory(addr, n)
                        if n == 8: reads[label] = hex(u64(d))
                        elif n == 4: reads[label] = hex(u32(d))
                        else: reads[label] = d[0]
                    except Exception as e:
                        reads[label] = 'ERR ' + str(e)
                # try following the helper chain values in guest memory
                try:
                    p = int(reads.get('view_P', '0x0'), 16)
                    if 0xa02000000 <= p < 0xa3ffeff28 and (p & 7) == 0:
                        reads['P_54'] = hex(u32(r.memory(p + 0x54, 4)))
                        reads['P_d0'] = hex(u32(r.memory(p + 0xd0, 4)))
                    q = int(reads.get('obj_Q', '0x0'), 16)
                    if 0xa02000000 <= q < 0xa3ffefe8 and (q & 7) == 0:
                        reads['Q_words'] = r.memory(q, 0x18).hex()
                except Exception as e:
                    reads['chain_err'] = str(e)
            report['reads'] = reads
    finally:
        try: qmp(socks / 'qmp.sock', 'quit')
        except Exception: pass
        try: proc.wait(timeout=10)
        except Exception: proc.kill()
        log.close()
        for f in ('serial.log', 'qemu.log', 'screen.ppm'):
            if (card_dir / f).exists(): shutil.copyfile(card_dir / f, run / f)
        if a.card_out and card.exists():
            shutil.copyfile(card, a.card_out)
        (run / 'report.json').write_text(json.dumps(report, indent=2))
        # keep the WSL scratch dir small: the 4 GiB sparse card is not needed after the run
        shutil.rmtree(card_dir, ignore_errors=True)
    print(json.dumps({k: v for k, v in report.items() if k not in ('threads',)}, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
