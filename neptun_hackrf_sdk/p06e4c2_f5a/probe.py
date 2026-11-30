#!/usr/bin/env python3
"""Compile-only, both actual candidate TU commands, never link or execute."""
import json,pathlib,shlex,struct,subprocess
ROOT=pathlib.Path('/havoc'); OUT=pathlib.Path('/evidence'); SDK=pathlib.Path('/trace')
def require(ok,msg):
    if not ok: raise ValueError(msg)
def main():
    db=json.loads((ROOT/'build/compile_commands.json').read_text()); result={}
    for cpu,suffix in [('m0','/firmware/application/external/neptun_ui_lab/main.cpp'),('m4','/firmware/baseband/proc_neptun_memory.cpp')]:
        rows=[x for x in db if x['file'].endswith(suffix)]
        require(len(rows)==1,'candidate TU command count '+cpu)
        row=rows[0]; args=row.get('arguments') or shlex.split(row['command']); cwd=pathlib.Path(row['directory'])
        src=(cwd/pathlib.Path(row['file'])).resolve()
        idx=[i for i,x in enumerate(args) if not x.startswith('-') and (cwd/pathlib.Path(x)).resolve()==src]
        require(len(idx)==1 and args.count('-o')==1 and args.count('-c')==1,'compile shape')
        require(any(x.startswith('-mcpu=cortex-'+cpu) for x in args),'wrong CPU')
        require('arm-none-eabi' in pathlib.Path(args[0]).name,'wrong compiler')
        require(not any(x in args for x in ('-MD','-MMD','-MF','-MT','-MQ')),'dependency output flags')
        obj=OUT/('trace_'+cpu+'.o'); raw=OUT/('trace_'+cpu+'.bin')
        args[idx[0]]=str(SDK/'probe.cpp'); args[args.index('-o')+1]=str(obj)
        args+=['-fno-lto','-Wno-invalid-offsetof']
        (OUT/('trace_'+cpu+'_command.json')).write_text(json.dumps(args,indent=2)+'\n')
        subprocess.run(args,cwd=cwd,check=True)
        data=obj.read_bytes(); require(data[:7]==b'\x7fELF\x01\x01\x01' and struct.unpack_from('<HH',data,16)==(1,40),'not ARM REL')
        subprocess.run(['arm-none-eabi-objcopy','-O','binary','--only-section=.neptun_trace_abi',str(obj),str(raw)],check=True)
        require(raw.stat().st_size==40,'trace ABI table size')
        v=list(struct.unpack('<10I',raw.read_bytes()))
        require(v[:4]==[6728,8,4200,512] and v[5:]==[256,32,8,512,6696] and 0<v[4]<=248,'trace layout mismatch '+cpu)
        dis=subprocess.check_output(['arm-none-eabi-objdump','-dr',str(obj)],text=True)
        (OUT/('trace_'+cpu+'_disasm.txt')).write_text(dis)
        require('dmb' in dis,'DMB missing '+cpu)
        result[cpu]={'layout':v,'panic_end':8+v[4],'dmb_present':True}
    report={'status':'F5A_ARM_LAYOUT_PASS','cores':result,'scope':'compile-only; no runtime ownership, ordering or producer proof'}
    (OUT/'trace_report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
if __name__=='__main__':main()
