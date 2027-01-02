#!/usr/bin/env python3
"""Run a Fenestra v1.0 Zf card-boot QEMU test with zf-focal-length (WSL python3).

Adapted from tmp/battery-v4-qemu/run_qemu.py (same QEMU binary, card format,
QMP key injection and GDB memory reads). Card is a fresh raw exFAT image
copied from --card-in when given, and written back to --card-out so a second
boot can verify persisted preferences.

Run inside WSL:
  python3 /mnt/c/.../plugin/zf-focal-length/tools/qemu_run.py --name t1 --seconds 35
"""
import argparse, hashlib, json, os, re, shutil, struct, subprocess, sys, time, zlib
from pathlib import Path

WS = Path(os.environ.get('ZF_WS', '/path/to/nikon-firmware'))  # set ZF_WS to the workspace root when running this copy
QEMU = os.environ.get('ZF_QEMU', '/home/zihao/zf-qemu/.cache/build-evf/qemu-system-aarch64')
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
    ap.add_argument('--actions', default=None, help='comma list: menu|ok|left|right|up|down|wait:S|shot:name|patchzoom|zoombp')
    ap.add_argument('--card-in', default=None)
    ap.add_argument('--card-out', default=None)
    ap.add_argument('--run-root', default=str(OUT))
    ap.add_argument('--lens', default=None, help='override zf-lens-settings=F:A in the machine options')
    ap.add_argument('--no-lens-settings', action='store_true', help='drop zf-lens-settings (QEMU default synthetic 10-1000mm zoom replies)')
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
        if 'zf-lens-settings=' in x:
            import re as _re
            if a.lens:
                cmd[i] = _re.sub(r'zf-lens-settings=[0-9]+:[0-9]+', 'zf-lens-settings=' + a.lens, x)
            elif a.no_lens_settings:
                cmd[i] = _re.sub(r',zf-lens-settings=[0-9]+:[0-9]+', '', x)
        if x == '-bios': cmd[i + 1] = str(RT / 'bios.eg.bin')
        elif x == '-serial': cmd[i + 1] = 'file:' + str(run / 'serial.log')
        elif x == '-qmp': cmd[i + 1] = f'unix:{socks / "qmp.sock"},server=on,wait=off'
        elif x == '-gdb': cmd[i + 1] = f'unix:{socks / "gdb.sock"},server=on,wait=off'
        elif x == '-drive':
            parts = cmd[i + 1].split(',')
            fields = dict(p.split('=', 1) for p in parts)
            if fields['id'] in ('zf-sd', 'zf-microsd'):
                cmd[i + 1] = f'if=none,id={fields["id"]},format=raw,file={card}'
    (run / 'command.json').write_text(json.dumps({'command': cmd, 'card': str(card)}, indent=2))
    log = (run / 'qemu.log').open('wb')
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
                    fn = run / (tag + '.ppm')
                    qmp(socks / 'qmp.sock', 'screendump', {'filename': str(fn)})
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
                    if act == 'patchzoom':
                        # QEMU zf_profile forces 0x2870 payload[20]=[24]=[25] (prime-like);
                        # patch the parsed buffer's min/max bytes to the model's declared
                        # default zoom codes (24 = 10 mm, 183 = 1000 mm) to exercise class 1.
                        qmp(socks / 'qmp.sock', 'stop')
                        time.sleep(0.3)
                        ths = []
                        rep = r.cmd('qfThreadInfo')
                        while rep.startswith('m'):
                            ths.extend(rep[1:].split(',')); rep = r.cmd('qsThreadInfo')
                        done = None
                        for t in ths:
                            try:
                                if r.cmd('Hg' + t) != 'OK': continue
                                if u32(r.memory(0xa04706b44, 4)) != 1: continue
                                flg = u32(r.memory(0xa046f8500, 4)) & 1
                                slots = {}
                                for slot in (0, 1):
                                    base = 0xa047004b4 + slot * 0x104
                                    cur = r.memory(base, 0x20)
                                    new = bytearray(cur); new[0x14] = 24; new[0x15] = 183
                                    ack = r.cmd(f'M{base:x},{len(new):x}:{new.hex()}')
                                    back = r.memory(base, 0x20)
                                    slots[slot] = {'base': hex(base), 'ack': ack,
                                                   'before': cur.hex(), 'after': back.hex(),
                                                   'changed': back == bytes(new)}
                                done = {'thread': t, 'flag': flg, 'slots': slots}
                                break
                            except Exception as ex:
                                done = {'error': str(ex)}
                        report['zoom_patch'] = done
                        qmp(socks / 'qmp.sock', 'cont')
                        time.sleep(0.25); continue
                    if act == 'zoombp':
                        # Deterministic zoom-branch test: break at the helper's min/max
                        # byte loads (0x48300318), inject w11=24 w12=183 and skip both
                        # loads, repeat for a few helper calls, then stop at the next hit.
                        res = {'hits': []}
                        try:
                            qmp(socks / 'qmp.sock', 'stop')
                            time.sleep(0.2)
                            ths = []
                            rep = r.cmd('qfThreadInfo')
                            while rep.startswith('m'):
                                ths.extend(rep[1:].split(',')); rep = r.cmd('qsThreadInfo')
                            thsel = None
                            for t in ths:
                                try:
                                    if r.cmd('Hg' + t) == 'OK' and u32(r.memory(0xa04706b44, 4)) == 1:
                                        thsel = t; break
                                except Exception:
                                    pass
                            res['thread'] = thsel
                            # break after both stock focal-range globals are loaded
                            # (0x483002f8 mov w13,wzr), inject lo=240 hi=700 and skip it
                            bp = 0x483002f8
                            if thsel:
                                r.cmd('Hg' + thsel)
                                res['bp_set'] = r.cmd(f'Z0,{bp:x},4')
                                for _ in range(4):
                                    stop = r.cmd('c')
                                    hit = {'stop': stop[:40]}
                                    m = re.search(r'thread:([0-9a-fp.]+);', stop)
                                    if m:
                                        r.cmd('Hg' + m.group(1))
                                    rg = r.regs()
                                    hit['pc'] = hex(rg[32])
                                    r.setreg(11, 240)
                                    r.setreg(12, 700)
                                    r.setreg(32, 0x483002fc)
                                    res['hits'].append(hit)
                                # VM is stopped at the 4th hit; previous 3 calls used zoom codes.
                                qmp(socks / 'qmp.sock', 'screendump', {'filename': str(run / 'zoombp.ppm')})
                                shots.append('zoombp')
                                st = r.memory(STATE_VA, 76)
                                res['state_at_hit'] = {
                                    'enabled': u32(st[4:8]),
                                    'last_signed': struct.unpack('<i', st[8:12])[0],
                                    'a_calls': u32(st[12:16]), 'b_calls': u32(st[16:20]),
                                    'stage': u32(st[28:32]), 'hide_prime': u32(st[60:64]),
                                    'lens_class': u32(st[64:68]),
                                    'min_code': u32(st[68:72]), 'max_code': u32(st[72:76]),
                                }
                                res['bp_rm'] = r.cmd(f'z0,{bp:x},4')
                            report['zoom_bp'] = res
                            qmp(socks / 'qmp.sock', 'cont')
                            time.sleep(0.1)
                        except Exception as ex:
                            res['error'] = str(ex)
                            report['zoom_bp'] = res
                            try:
                                r.cmd(f'z0,483002f8,4')
                            except Exception:
                                pass
                            try:
                                qmp(socks / 'qmp.sock', 'cont')
                            except Exception:
                                pass
                        continue
                    raise SystemExit('unknown action: ' + act)
                report['shots'] = shots
            # stop and sample memory
            qmp(socks / 'qmp.sock', 'stop')
            qmp(socks / 'qmp.sock', 'screendump', {'filename': str(run / 'screen.ppm')})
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
                    st = r.memory(STATE_VA, 76)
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
                        'hide_prime': u32(st[60:64]),
                        'lens_class': u32(st[64:68]),
                        'min_code': u32(st[68:72]),
                        'max_code': u32(st[72:76]),
                    }
                except Exception as e:
                    report['state_err'] = str(e)
                for label, addr, n in [
                    ('view_P', 0xa033749d0, 8), ('obj_Q', 0xa03401c20, 8),
                    ('lens_proto', 0xa046e6d1c, 4), ('focal_cache', 0xa0297ba84, 4),
                    ('lens_mode', 0xa04706b44, 4), ('lens_buf_flag', 0xa046f8500, 4),
                    ('focal_lo', 0xa0297ba90, 4), ('focal_hi', 0xa0297ba94, 4),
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
                # stock parsed 0x2870 lens buffer (field getter 0x41067d10 path)
                try:
                    for slot in (0, 1):
                        base = 0xa047004b4 + slot * 0x104
                        reads[f'lens_buf{slot}'] = r.memory(base, 0x20).hex()
                except Exception as e:
                    reads['lens_buf_err'] = str(e)
                # try following the helper chain values in guest memory
                try:
                    p = int(reads.get('view_P', '0x0'), 16)
                    if 0xa02000000 <= p < 0xa3ffeff28 and (p & 7) == 0:
                        reads['P_54'] = hex(u32(r.memory(p + 0x54, 4)))
                        reads['P_d0'] = hex(u32(r.memory(p + 0xd0, 4)))
                    q = int(reads.get('obj_Q', '0x0'), 16)
                    if 0xa02000000 <= q < 0xa3ffeffe8 and (q & 7) == 0:
                        qd = r.memory(q, 0x18)
                        reads['Q_words'] = qd.hex()
                        idx = u32(qd[8:12]) - 1
                        rp = u64(qd[0x10:0x18])
                        reads['R_ptr'] = hex(rp)
                        if 0 <= idx < 0x40 and 0xa02000000 <= rp < 0xa3ffefe00 and (rp & 7) == 0:
                            sp = u64(r.memory(rp + idx * 8, 8))
                            reads['S_ptr'] = hex(sp)
                            if 0xa02000000 <= sp < 0xa3ffeffa0 and (sp & 7) == 0:
                                reads['S_head'] = r.memory(sp, 0x80).hex()
                                reads['S_tail'] = r.memory(sp + 0x80, 0x80).hex()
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
