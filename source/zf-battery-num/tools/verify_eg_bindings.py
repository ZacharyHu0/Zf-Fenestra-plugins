"""Read-only original-EG binding checks for zf-battery-num (159 checks).

Usage:
  python tools/verify_eg_bindings.py --eg <stock Zf C3.01 EG image> \
      --shared <Ghidra Zf-C3.01-EG export dir containing functions/> --out <new output dir>

The EG image must be 79,144,343 B with SHA-256
0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8.
Host-only/read-only; no camera, firmware write or network access.
"""
from pathlib import Path
import argparse,hashlib,json,re,struct
PLUGIN=Path(__file__).resolve().parents[1]
ap=argparse.ArgumentParser()
ap.add_argument('--eg',type=Path,required=True,help='stock Nikon Zf C3.01 EG image')
ap.add_argument('--shared',type=Path,required=True,help='Ghidra Zf-C3.01-EG export dir containing functions/')
ap.add_argument('--module',type=Path,default=PLUGIN/'src'/'battery_zf')
ap.add_argument('--out',type=Path,required=True,help='new output directory for verification.json')
args=ap.parse_args()
EG=args.eg.resolve(); SHARED=args.shared.resolve()
MODULE=args.module.resolve()
out=args.out.resolve()
out.mkdir(parents=True,exist_ok=False)
result={'status':'STARTED','execution':'host checks only; no target CPU/device/network', 'checks':[]}
def check(name,actual,expected):
    ok=actual==expected
    result['checks'].append(dict(name=name,actual=actual,expected=expected,passed=ok))
    assert ok,(name,actual,expected)
def offset(a):
    return a-0xa02808000+0x4777000 if a>=0xa00000000 else a-0x40160000
def raw(a,n):return data[offset(a):offset(a)+n]
def u64(a):return struct.unpack('<Q',raw(a,8))[0]
try:
    data=EG.read_bytes()
    check('EG bytes',len(data),79144343)
    check('EG sha256',hashlib.sha256(data).hexdigest(),'0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8')
    entries=set(re.findall(r'FN\(0x([0-9a-f]+)',(MODULE/'native_payload.c').read_text()+
        (MODULE/'native_preferences.h').read_text()))
    entries.update(['4033083c','40334634','4033105c','40400384','403a5a38','4041c9d0',
        '4033459c','40328d14','40424210','40424408','4042460c','4041fac4','40431a58',
        '406b2bb8','406b0ae4','405a8fb8','40e7edc4','4041d8b4','4041eaf4','40330a8c',
        '40331a40','40331ae8','4033200c','403320bc','403321e4','40332290','4042c040',
        '40336400','403367a4','403385f4','402f7540','402f7650','402f76f8','402f79a4',
        '402f788c','402f8180','402f8354','402f866c','402f877c','408949ec','40895a90'])
    result['functions']=[]
    for entry in sorted(entries):
        meta=json.loads((SHARED/'functions'/entry[:4]/(entry+'.json')).read_text())
        ranges=re.findall(r'([0-9a-f]+)-([0-9a-f]+)',meta['body_ranges_inclusive'])
        body=b''.join(raw(int(a,16),int(b,16)-int(a,16)+1) for a,b in ranges)
        check(entry+' body bytes',len(body),meta['body_bytes'])
        check(entry+' raw body sha256',hashlib.sha256(body).hexdigest(),meta['body_sha256'])
        result['functions'].append(meta)
    for group,descriptor,items in [(0x15,0xa02834568,0xa028369a0),(0x16,0xa02834578,0xa02836b30),(0x17,0xa02834588,0xa02836cc0)]:
        check('group %x descriptor'%group,u64(0x429e86c8+group*8),descriptor)
        check('group %x count'%group,raw(descriptor+2,1)[0],5)
        check('group %x items'%group,u64(descriptor+8),items)
    check('compound group table',raw(0xa028333e0,8).hex(),'15161718191a2a54')
    check('Zf native menu default font class (text 866)',raw(0x4314d00d+866,1).hex(),'00')
    properties=struct.unpack('<429I',raw(0xa02840264,429*4))
    check('battery level property at bulk index 60',properties[60],0x2331)
    check('battery source property at bulk index 63',properties[63],0x2332)
    result['bulk_properties_60_63']=[hex(x) for x in properties[60:64]]
    result['bindings']={
        'snapshot':'40e7ed74: locked copy 140 bytes; percentages +34/+5c/+84',
        'preview_state':'40431a58: bulk properties -> a0341cb47, a0341cb4a',
        'colors':'40424210/40424408/4042460c -> item2 native flags/color; no new threshold',
        'render':'403a5a38 -> 40400384 (GUI mutex) -> 4033105c -> surface +b0/+48',
        'native_originals':'40334634/4033083c; append after stock traversal',
        'compound':'4041c9d0 attaches group roots; 40331ae8 walks group+d0 records, excludes record+12 nonzero, writes child absolute rect at +10',
        'background':'vgGetPixels before digits; vgSetPixels before next stock traversal',
        'scope':'EG GUI consumer/render evidence; Linux participation in state transport remains separate'}
    result['limitations']=['Static inferred C, not original source','No camera execution or display verification','VG backing and target switching require hardware verification']
    result['status']='PASS'
except Exception as e:
    result['status']='FAIL';result['error']=repr(e);raise
finally:
    result['checks_total']=len(result['checks'])
    (out/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({k:result[k] for k in ['status','checks_total']},indent=2))
