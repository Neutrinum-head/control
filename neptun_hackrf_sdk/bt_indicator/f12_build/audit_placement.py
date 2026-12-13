#!/usr/bin/env python3
"""Read-only audit of pinned #59 artifacts. Does not reserve or access device RAM."""
import argparse, hashlib, json, re, struct, zipfile
from pathlib import Path
from tempfile import TemporaryDirectory
import shutil

def require(condition, message):
    if not condition: raise ValueError(message)

def sha(path):
    h=hashlib.sha256()
    with open(path,'rb') as f:
        for block in iter(lambda:f.read(1024*1024),b''):h.update(block)
    return h.hexdigest()

def overlap(a,b): return a[0]<b[1] and b[0]<a[1]
def inside(a,b): return b[0]<=a[0]<a[1]<=b[1]
def extent(a,n):
    require(0<=a<2**32 and 0<n<=2**32-a,'invalid extent')
    return (a,a+n)

class Elf:
    def __init__(self,path):
        self.data=Path(path).read_bytes(); d=self.data
        require(d[:7]==b'\x7fELF\x01\x01\x01','not ELF32 LE')
        h=struct.unpack_from('<16sHHIIIIIHHHHHH',d)
        require(h[1]==2 and h[2]==40,'not ARM executable')
        off,size,num,strings=h[6],h[11],h[12],h[13]
        require(size==40 and 0<strings<num and off+num*size<=len(d),'section table')
        self.sections=[struct.unpack_from('<10I',d,off+i*size) for i in range(num)]
        s=self.sections[strings]; self.names=d[s[4]:s[4]+s[5]]
        self.byname={self.string(self.names,s[0]):s for s in self.sections}
        self.symbols=[]
        for s in self.sections:
            if s[1]!=2: continue
            require(s[9]==16 and s[5]%16==0,'symtab extent')
            st=self.sections[s[6]]; names=d[st[4]:st[4]+st[5]]
            for p in range(s[4],s[4]+s[5],16):
                n,a,z,info,other,idx=struct.unpack_from('<IIIBBH',d,p)
                self.symbols.append((self.string(names,n),a,z,info&15,idx))
    @staticmethod
    def string(s,i): return s[i:s.index(b'\0',i)].decode('utf8',errors='replace')
    def sym(self,name):
        found=[s for s in self.symbols if s[0]==name and s[4]!=0]
        require(len(found)==1,'missing/ambiguous symbol '+name);return found[0]
    def region(self,name):
        s=self.byname[name];return extent(s[3],s[5])
    def value32(self,name):
        _,a,z,_,idx=self.sym(name);s=self.sections[idx]
        require(z==4 and s[1]!=8 and inside(extent(a,4),extent(s[3],s[5])),'invalid reference object')
        return struct.unpack_from('<I',self.data,s[4]+a-s[3])[0]

def validate_slot(region,owner,bss,protected):
    require(region[0]%8==0 and region[1]-region[0]==264,'slot size/alignment')
    require(inside(region,owner) and inside(owner,bss),'slot outside linker-owned BSS')
    require(not any(overlap(region,r) for r in protected),'slot overlaps another owner')

def audit(zpath,output):
    require(sha(zpath)=='77841d98569c8e50078b2e8ff101418c7ac10ff614be16facff8e758b61479bb','archive SHA mismatch')
    with zipfile.ZipFile(zpath) as z, TemporaryDirectory() as d:
        for name in ['application.elf','baseband_neptun_memory.elf','application.map','baseband_neptun_memory.map']:
            with z.open('evidence/elf/'+name) as src,open(Path(d)/name,'wb') as dst:shutil.copyfileobj(src,dst)
        def js(n):return json.loads(z.read(n))
        m0,m4=Elf(Path(d)/'application.elf'),Elf(Path(d)/'baseband_neptun_memory.elf')
        abi=[js('evidence/abi_'+k+'/abi_'+c+'.json') for k in ['common','candidate'] for c in ['m0','m4']]
        require(all(x==abi[0] for x in abi) and len(abi[0])==393,'ABI mismatch')
        a=abi[0]; require((a['sizeof.SharedMemory'],a['offset.SharedMemory.bb_data'],a['width.SharedMemory.bb_data'])==(6728,4200,2496),'ABI geometry')
        require(m0.value32('shared_memory')==m4.value32('shared_memory')==0x10090000,'shared base mismatch')
        r=js('evidence/E4C2_report.json');require(r['status']=='E4C2_COMBINED_STATIC_PASS','baseline not qualified')
        require(r['combined']['m0_bytes']==19856 and r['combined']['m4_bytes']==20260,'image geometry')
        stacks,data,bss=[m4.region(x) for x in ['.stacks','.data','.bss']]
        heap=tuple(m4.sym(x)[1] for x in ['__heap_base__','__heap_end__'])
        m0heap=tuple(m0.sym(x)[1] for x in ['__heap_base__','__heap_end__'])
        m0ram=tuple(m0.sym(x)[1] for x in ['__ram_start__','__ram_end__'])
        require(stacks==(0x10000000,0x10001400) and data==(0x10001400,0x10001474) and bss==(0x10001474,0x10003de8) and heap==(0x10003de8,0x10020000),'M4 layout changed')
        require(m0ram==(0x20000000,0x20010000) and m0heap==(0x200052c8,0x20010000),'M0 layout changed')
        w=m4.sym('_ZN12_GLOBAL__N_14workE');owner=extent(w[1],w[2]);require(w[2]==2048 and w[3]==1,'work object')
        candidate=extent(w[1],264)
        all_objects=[(n,extent(v,s)) for n,v,s,t,i in m4.symbols if t==1 and s and n!=w[0] and v>=0x10000000 and v<0x10020000]
        protected=[stacks,data,heap,m0ram,(0x10080000,0x10090000),(0x10090000,0x10092000)]+[x[1] for x in all_objects]
        validate_slot(candidate,owner,bss,protected)
        tests=[('outside owner',(owner[0]-8,owner[0]+256),owner,bss,protected),('unaligned',(owner[0]+1,owner[0]+265),owner,bss,protected),('oversize',(owner[0],owner[0]+272),owner,bss,protected),('overlap',candidate,owner,bss,protected+[candidate]),('outside bss',candidate,owner,(bss[0],owner[0]),protected),('heap',extent(heap[0],264),extent(heap[0],264),heap,protected)]
        for n,rr,oo,bb,pp in tests:
            try: validate_slot(rr,oo,bb,pp)
            except ValueError: continue
            raise ValueError('negative fixture accepted: '+n)
        out={'status':'BASELINE_STATIC_MAP_PASS; F12_NATIVE_PLACEMENT_NOT_TESTED','archive_sha256':sha(zpath),'elf_sha256':{c:sha(Path(d)/p) for c,p in [('M0','application.elf'),('M4','baseband_neptun_memory.elf')]},'abi_fields':len(a),'shared_reference_both':'0x10090000','shared_object':extent(0x10090000,6728),'bb_union':extent(0x10090000+4200,2496),'bb_data':extent(0x10090000+4200,512),'unallocated_by_struct_not_proven_free':(0x10090000+6728,0x10092000),'m4_stacks':stacks,'m4_data':data,'m4_bss':bss,'m4_heap':heap,'m0_heap':m0heap,'m0_ram':m0ram,'baseline_work':owner,'hypothetical_subrange_only':candidate,'other_m4_objects_checked':len(all_objects),'negative_fixtures_rejected':len(tests),'scope':'Existing #59 placement only; hypothetical 264-byte subrange is not reserved for F12. No runtime or firmware writes.'}
        output.write_text(json.dumps(out,indent=2)+'\n');print(json.dumps(out,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('archive',type=Path);p.add_argument('output',type=Path);a=p.parse_args();audit(a.archive,a.output)
