#!/usr/bin/env python3
"""F12 extra build gates; execute only in existing pinned GCC container.
Does not replace stock CI, change linker, SDK, ABI, or release admission.
"""
import argparse, hashlib, json, pathlib, re, shlex, struct, subprocess, sys
from audit_placement import Elf, require, sha, inside, extent
from qualify_native_slot import emit, verify, check_m4
P=pathlib.Path
M4_TARGET='baseband_neptun_memory.elf'
M0_SRC='firmware/application/external/neptun_ui_lab/main.cpp'
M4_SRC='firmware/baseband/proc_neptun_memory.cpp'
M0_SECTION='.external_app_neptun_ui_lab'
HEADER='f12_native_address.generated.hpp'
RAM_M4=(0x10000000,0x10020000)
RESERVE=2048
# Exact RX OWNER source contract (8 transport + 2 ownership headers).
# Do not accept a substitute header merely because the count matches.
EXPECTED_HEADERS=frozenset((
    'f12_time_scope.hpp','f12_feature_transaction.hpp','f12_finite_capture.hpp',
    'f12_capture_observer.hpp','f12_ipc_payload.hpp','f12_native_mailbox.hpp',
    'f12_native_codec.hpp','f12_target_bridge.hpp',
    'f12_rx_owner_gate.hpp','f12_native_rx_owner.hpp',
    'f12_display_timing.hpp','f12_display_view.hpp','f12_stream_wire.hpp'))
M4_ONLY_HEADERS=frozenset(('f12_stream_core.hpp','f12_stream_native.hpp','f12_audio_session.hpp','f12_pcm_blocks.hpp'))

def output(p,v):
    p.write_text(json.dumps(v,indent=2,sort_keys=True)+'\n')
    return v

def command(args,**kw):
    return subprocess.check_output(args,text=True,**kw)

def paths(root):
    return root/'build/firmware/baseband'/M4_TARGET,root/'build/firmware/application/application.elf',root/P(M0_SRC).parent/HEADER

def inventory(root):
    db=root/'build/compile_commands.json'; require(db.is_file(),'configure first')
    rows=json.loads(db.read_text()); out={}
    for role,src in [('M0',M0_SRC),('M4',M4_SRC)]:
        source=(root/src).resolve(); selected=[]
        for r in rows:
            cwd=P(r['directory']); f=(cwd/P(r['file'])).resolve()
            if f==source: selected.append(r)
        require(len(selected)==1,'expected unique '+role+' compile row')
        r=selected[0]; args=r.get('arguments') or shlex.split(r['command']); cwd=P(r['directory'])
        require(args.count('-c')==1 and args.count('-o')==1,'unexpected command '+role)
        require('-mcpu=cortex-'+role.lower() in args and '-mthumb' in args,'wrong CPU '+role)
        require(not any(x=='-flto' or x.startswith('-flto=') for x in args),'unexpected LTO '+role)
        require(not any(x in args for x in ('-MD','-MMD','-MF','-MT','-MQ')),'unexpected dependency flags '+role)
        compiler=P(args[0]); require(compiler.name=='arm-none-eabi-g++','wrong compiler')
        require(command([args[0],'-dumpfullversion','-dumpversion']).strip()=='9.2.1','wrong compiler version')
        obj=(cwd/P(args[args.index('-o')+1])).resolve()
        require(root/'build' in obj.parents,'object outside build')
        if role=='M4': require(M4_TARGET+'.dir' in str(obj),'wrong M4 target object')
        headers=sorted(source.parent.glob('f12_*.hpp'))+sorted(source.parent.glob('f12_*.h'))
        names=[p for p in headers if p.name!=HEADER]
        expected=EXPECTED_HEADERS|(M4_ONLY_HEADERS if role=='M4' else frozenset())
        require({p.name for p in names}==expected,'wrong target-local F12 header inventory '+role)
        sources={p.name:sha(p) for p in names+[source]}
        if role=='M4': sources['f12_host/f12_audio_causal.hpp']=sha(source.parent/'f12_host/f12_audio_causal.hpp')
        for name in ('bt_wire.hpp','mod_view.hpp')+ (('capture_bt.hpp','ble_sync.hpp','iq_energy.hpp','rx_m4_adapter.hpp','rx_bt_adapter.hpp') if role=='M4' else ()):
            sources[name]=sha(source.parent/name)
        out[role]={'args':args,'cwd':str(cwd),'src':str(source),'sources':sources,'object':str(obj)}
    for name in sorted(EXPECTED_HEADERS):
        require(out['M0']['sources'][name]==out['M4']['sources'][name], 'F12 shared header hash mismatch '+name)
    return out

def early(root,evidence):
    m4,m0,header=paths(root); evidence.mkdir(parents=True,exist_ok=False)
    rows=inventory(root)
    require(not any(p.exists() for p in (m4,m0,header,P(rows['M0']['object']),P(rows['M4']['object']))),'not a clean candidate build')
    link= root/'build/firmware/baseband/CMakeFiles'/ (M4_TARGET+'.dir')/'link.txt'
    require(link.is_file() and M4_TARGET in link.read_text(),'missing configured M4 link target')
    with (evidence/'early_m4.log').open('w') as f:
        subprocess.run(['cmake','--build',str(root/'build'),'--target',M4_TARGET,'--','-j2'],check=True,stdout=f,stderr=subprocess.STDOUT)
    require(m4.is_file() and P(rows['M4']['object']).is_file(),'M4 build did not emit expected files')
    require(not m0.exists() and not P(rows['M0']['object']).exists() and not header.exists(),'early build touched M0')
    slot=emit(m4,header,evidence/'address_manifest.json')
    return output(evidence/'early.json',{'status':'EARLY_M4_LINK_PASS','inventory':rows,'link_sha256':sha(link),'address':slot,'header_sha256':sha(header)})

def signature(path):
    """Allocated ARM REL sections and relocations (debug metadata excluded)."""
    d=path.read_bytes(); require(d[:7]==b'\x7fELF\x01\x01\x01','ELF32 LE required')
    h=struct.unpack_from('<16sHHIIIIIHHHHHH',d); require(h[1:4]==(1,40,1),'ARM REL required')
    require(h[11]==40 and 0<h[13]<h[12] and h[6]+h[12]*40<=len(d),'section table')
    sh=[struct.unpack_from('<10I',d,h[6]+i*40) for i in range(h[12])]
    def data(i):
        s=sh[i];require(s[1]!=8 and s[4]+s[5]<=len(d),'file extent');return d[s[4]:s[4]+s[5]]
    def string(b,n):
        require(0<=n<len(b) and b'\0' in b[n:],'string table');return b[n:].split(b'\0',1)[0].decode('utf8')
    names=[string(data(h[13]),s[0]) for s in sh]; out={}; rel=[]
    for i,s in enumerate(sh):
        if s[2]&2 and s[5]:
            require(names[i] not in out,'duplicate allocated name')
            out[names[i]]=[s[1],s[2],s[5],s[8],None if s[1]==8 else hashlib.sha256(data(i)).hexdigest()]
        if s[1] in (4,9) and sh[s[7]][2]&2 and sh[s[7]][5]:
            sym=sh[s[6]]; require(sym[1]==2 and sym[9]==16,'symbol table'); syms=data(s[6]); strings=data(sym[6]); n=12 if s[1]==4 else 8
            require(s[9]==n and s[5]%n==0,'relocation extent')
            for k in range(0,s[5],n):
                offset,info=struct.unpack_from('<II',data(i),k); j=info>>8
                require(j*16+16<=len(syms),'relocation symbol')
                sn,v,z,ty,other,idx=struct.unpack_from('<IIIBBH',syms,j*16)
                # Canonical target by section/name/value rather than table index.
                sec=names[idx] if idx<len(names) else str(idx)
                rel.append([names[s[7]],offset,info&255,string(strings,sn),sec,v,z,ty,other,struct.unpack_from('<i',data(i),k+8)[0] if n==12 else None])
    return {'sections':out,'relocations':sorted(rel,key=lambda x:(x[0],x[1],x[2],x[3]))}

def stack_rows(path,limit):
    result=[]
    for line in path.read_text().splitlines():
        name,n,kind=line.rsplit('\t',2); n=int(n)
        require(kind=='static' and 0<=n<=limit,'stack frame exceeds gate: '+line)
        result.append([name,n])
    require(result,'no stack frames'); return sorted(result,key=lambda x:-x[1])

def stack(root,evidence):
    m4,_,header=paths(root); early_record=json.loads((evidence/'early.json').read_text())
    require(sha(header)==early_record['header_sha256'],'generated header changed')
    require(json.loads(json.dumps(check_m4(m4)))==early_record['address'],'early M4 changed')
    rows=inventory(root);require(rows==early_record['inventory'],'source/compile inventory changed')
    report={}
    for role,limit in [('M0',4096),('M4',384)]:
        r=rows[role]; obj=evidence/(role+'_stack.o');su=obj.with_suffix('.su')
        require(not obj.exists() and not su.exists(),'stale stack probe')
        a=r['args'].copy();a[a.index('-o')+1]=str(obj);a.append('-fstack-usage')
        subprocess.run(a,cwd=r['cwd'],check=True);require(su.is_file(),'missing stack output')
        frames=stack_rows(su,limit)
        if role=='M4':require(any('__wrap_update_performance_counters' in n for n,_ in frames),'missing original wrapper frame')
        dis=command(['arm-none-eabi-objdump','-dr',str(obj)]);require(re.search(r'\bdmb\b',dis),'no DMB '+role)
        (evidence/(role+'_disasm.txt')).write_text(dis)
        (evidence/(role+'_symbols.txt')).write_text(command(['arm-none-eabi-nm','-S','--size-sort',str(obj)]))
        sig=signature(obj);output(evidence/(role+'_signature.json'),sig)
        report[role]={'command':a,'frames':frames,'limit':limit,'max_frame':frames[0][1],'allocated_bytes':sum(x[2] for x in sig['sections'].values()),'dmb':len(re.findall(r'\bdmb\b',dis))}
    return output(evidence/'stack.json',{'status':'INDIVIDUAL_FRAME_AND_CODE_PROBE_PASS','roles':report,'scope':'M4 original 384 B; M0 process stack hard ceiling 4096 B per frame, not cumulative stack proof'})

def final_layout(m4,m0,manifest):
    r=verify(m4,m0,manifest);e=Elf(m0); n,a,z,t,i=e.sym('f12_native_slot_address');s=e.sections[i]
    require(t==1 and z==4 and s==e.byname[M0_SECTION] and s[2]&2,'M0 address symbol outside app')
    # The address value must be literal, not exporter-relocated by an ABS32 entry.
    for rel in e.sections:
        if rel[1] not in (4,9) or rel[7]!=i:continue
        size=12 if rel[1]==4 else 8
        require(rel[9]==size and rel[5]%size==0,'M0 relocation extent')
        for off in range(rel[4],rel[4]+rel[5],size):
            dest=struct.unpack_from('<I',e.data,off)[0]
            require(not a<=dest<a+4,'address constant has relocation')
    for cpu,elf in [('M0',e),('M4',Elf(m4))]:
        heap=tuple(elf.sym(n)[1] for n in ('__heap_base__','__heap_end__'))
        stacks=elf.region('.stacks');data=elf.region('.data');bss=elf.region('.bss')
        require(stacks[1]<=data[0] and data[1]<=bss[0] and bss[1]<=heap[0]<heap[1],cpu+' RAM overlap')
        require(elf.sym('__process_stack_size__')[1]==4096,cpu+' process stack changed')
        r[cpu]={'heap':heap,'nominal_heap':heap[1]-heap[0],'stacks':stacks,'data':data,'bss':bss}
    require(r['M4']['nominal_heap']>=65536,'M4 nominal core below original gate')
    return r

def budget(report,ppma,m4bin):
    c=report['combined']; require(report['status']=='E4C2_COMBINED_STATIC_PASS' and report['candidate_tu_abi']==393 and report['abi']['entries']==393 and report['regression_apps']==5,'stock combined gate absent')
    require(len(report['negative_fixtures'])>=12 and all(x['status']=='REJECTED' for x in report['negative_fixtures']),'stock negative controls absent')
    require(c['m0_bytes']<=32768 and c['m4_bytes']==m4bin.stat().st_size,'image budgets')
    require(c['ppma_bytes']==ppma.stat().st_size==c['m0_bytes']+c['m4_bytes']+4 and sha(ppma)==c['sha256'],'PPMA identity')
    reserve=65536-c['ppma_bytes'];require(reserve>=RESERVE,'combined reserve <2048')
    return {'m0_bytes':c['m0_bytes'],'m4_bytes':c['m4_bytes'],'ppma_bytes':c['ppma_bytes'],'reserve':reserve,'ppma_sha256':sha(ppma)}

def final(root,evidence,combined):
    m4,m0,header=paths(root); rows=inventory(root); old=json.loads((evidence/'early.json').read_text()); require(rows==old['inventory'] and sha(header)==old['header_sha256'],'source/command/header changed')
    stacks=json.loads((evidence/'stack.json').read_text());require(stacks['status']=='INDIVIDUAL_FRAME_AND_CODE_PROBE_PASS','stack audit missing')
    for role,r in rows.items():
        actual=signature(P(r['object'])); expected=json.loads((evidence/(role+'_signature.json')).read_text());require(actual==expected,'actual object differs from stack probe '+role)
    lay=final_layout(m4,m0,evidence/'address_manifest.json')
    bud=budget(json.loads(combined.read_text()),m0.parent/'neptun_ui_lab.ppma',m4.parent/'NME2.bin')
    return output(evidence/'final.json',{'status':'F12_NATIVE_EXTRA_STATIC_PASS','layout':lay,'budget':bud,'scope':'does not certify runtime stack high-water, bus access, lifecycle, or release admission'})

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('action',choices=['early','stack','final']);p.add_argument('--root',type=P,default=P('/havoc'));p.add_argument('--evidence',type=P,required=True);p.add_argument('--combined',type=P);a=p.parse_args();root=a.root.resolve();ev=a.evidence.resolve()
    require(root.is_dir(),'missing prepared SDK');require(a.action!='final' or a.combined is not None,'combined report required')
    result=early(root,ev) if a.action=='early' else stack(root,ev) if a.action=='stack' else final(root,ev,a.combined)
    print(json.dumps(result,indent=2))
