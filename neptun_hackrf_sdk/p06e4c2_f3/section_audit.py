#!/usr/bin/env python3
"""Read-only early placement audit, not a substitute for post-link QA."""
import argparse, hashlib, json, pathlib, struct, sys
F1_SHA='e9bb5fa42a525db85b6150e053bb40758ad85453af90b8858ba254289256cc7b'
F2_SHA='8af8bdabc439c7faf1ddfd6dfb709242706f840c0eb22e3d2cb581e52c487422'
TABLE='.rodata.ui.external_app.neptun_ui_lab.fsm_text'
LEAKS={'.rodata.str1.1','.rodata.CSWTCH.128','.rodata.CSWTCH.130'}
def require(ok,msg):
    if not ok: raise ValueError(msg)
def sha(b): return hashlib.sha256(b).hexdigest()
def inspect(p):
    b=p.read_bytes()
    require(b[:7]==b'\x7fELF\x01\x01\x01','not ELF32 LE')
    h=struct.unpack_from('<16sHHIIIIIHHHHHH',b)
    require(h[1:4]==(1,40,1) and h[11]==40 and h[12]>0 and 0<h[13]<h[12],'not supported ARM REL')
    require(h[6]+h[12]*40<=len(b),'truncated section table')
    sh=[struct.unpack_from('<10I',b,h[6]+i*40) for i in range(h[12])]
    def data(i):
        x=sh[i];require(x[1]!=8 and x[4]+x[5]<=len(b),'invalid file-backed section')
        return b[x[4]:x[4]+x[5]]
    def name_at(s,i):
        require(0<=i<len(s) and b'\0' in s[i:],'invalid name offset')
        return s[i:].split(b'\0',1)[0].decode('ascii')
    st=data(h[13]);names=[name_at(st,x[0]) for x in sh]
    outside={};inside={}
    for i,x in enumerate(sh):
        if not x[2]&2 or not x[5]:continue
        n=names[i]; require(n not in outside and n not in inside,'duplicate allocated section '+n)
        item={'type':x[1],'flags':x[2],'size':x[5],'align':x[8],'entsize':x[9],
              'sha256':None if x[1]==8 else sha(data(i))}
        # Match the pinned tier generator's ordered wildcard *ui*external_app*neptun_ui_lab*.
        import re
        (inside if n=='.external_app.app_neptun_ui_lab.application_information' or re.search('ui.*external_app.*neptun_ui_lab',n) else outside)[n]=item
    return {'sha256':sha(b),'inside':inside,'outside':outside}
def diff(ref,new):
    return {k:('new' if k not in ref else 'changed') for k,v in new.items() if ref.get(k)!=v}
def main():
    p=argparse.ArgumentParser();p.add_argument('f1',type=pathlib.Path);p.add_argument('f2',type=pathlib.Path);p.add_argument('report',type=pathlib.Path);p.add_argument('--candidate',type=pathlib.Path);a=p.parse_args()
    r=inspect(a.f1);n=inspect(a.f2)
    require(r['sha256']==F1_SHA and n['sha256']==F2_SHA,'wrong archived object digest')
    require(len(r['outside'])==14,'wrong F1 placement baseline')
    bad=diff(r['outside'],n['outside'])
    require(bad=={k:'new' for k in LEAKS},'negative control mismatch')
    out={'status':'ARCHIVED_CONTROLS_PASS','F1_outside_sections':r['outside'],'F2_rejected':bad,
         'scope':'section names, metadata and bytes only; not relocation equivalence or final placement'}
    if a.candidate:
        c=inspect(a.candidate);d=diff(r['outside'],c['outside']);t=c['inside'].get(TABLE)
        out.update(candidate_sha256=c['sha256'],candidate_rejected=d,local_table=t)
        out['status']='PREBUILD_PLACEMENT_PASS' if not d and t and t['size']==576 and t['type']==1 and not t['flags']&1 else 'REJECTED'
    a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(out,indent=2)+'\n')
    print(json.dumps({k:v for k,v in out.items() if k!='F1_outside_sections'},indent=2))
    return int(out['status']=='REJECTED')
if __name__=='__main__':sys.exit(main())
