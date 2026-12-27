"""Exact FileSink regression at the FatFs file boundary (synthetic bytes only).
Models the pinned SDK's missing bounce for unaligned direct-sector writes.
Not a physical SD or FatFs driver test. Negative uses the historical F17.8c.
"""
from pathlib import Path
import subprocess,tempfile
lane=Path(__file__).resolve().parent
path="neptun_hackrf_sdk/a05_spectrum_f6/main.cpp"
current=(lane/"main.cpp").read_text()
old=subprocess.check_output(["git","show","49a38a3c1ff76cc375bd60b7d84af0888352d423:"+path],cwd=lane,text=True)
def sink(s): return s[s.index("static F10E_STORAGE_ATTR bool write_exact"):s.index("// The stock SDK retains absolute Hz.")]
pre=r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#define F10E_STORAGE_ATTR
constexpr unsigned FR_OK=0;
using UINT=unsigned;
struct FIL{
    std::string bytes;
    unsigned direct=0,bad=0,calls=0,fail_at=0,short_at=0;
};
unsigned f_write(FIL* f,const void* p,unsigned n,UINT* written){
    ++f->calls;
    if(f->calls==f->fail_at){*written=0;return 1;}
    if(f->calls==f->short_at){*written=n-1;return FR_OK;}
    const char* s=(const char*)p;
    unsigned left=n;
    while(left){
        unsigned offset=f->bytes.size()%512;
        if(offset||left<512){
            unsigned take=std::min(left,512-offset);
            f->bytes.append(s,take);s+=take;left-=take;
        }else{
            unsigned take=left/512*512;
            ++f->direct;
            if(reinterpret_cast<uintptr_t>(s)%4){
                ++f->bad;
                // Model observable integrity failure; don't read outside the buffer.
                f->bytes.append(take,'?');
            }else f->bytes.append(s,take);
            s+=take;left-=take;
        }
    }
    *written=n;return FR_OK;
}
'''
tail=r'''
int main(){
    alignas(4) char buf[1024],input[1300];
    for(unsigned i=0;i<sizeof(input);++i)input[i]=char('0'+i%10);
    unsigned rejected=0,direct=0,calls=0;
    // Cover every FatFs sector offset and every source alignment.
    for(unsigned off=0;off<512;++off)for(unsigned align=0;align<4;++align){
      FIL f;f.bytes.assign(off,'X');std::string ref=f.bytes;
      for(unsigned batch=0;batch<5;++batch){
        FileSink h{&f,buf};
        for(unsigned n:{31u,49u,73u,128u,94u,523u,1024u,1055u,12u,3u}){
          assert(h(input+align,n));ref.append(input+align,n);
        }
        assert(h.flush());
      }
      if(f.bytes!=ref)++rejected;
      direct+=f.direct;calls+=f.calls;
    }
    FIL broken;broken.fail_at=1;FileSink a{&broken,buf};
    assert(a(input,10)&&!a.flush());
    FIL short_write;short_write.short_at=1;FileSink b{&short_write,buf};
    assert(b(input,10)&&!b.flush());
    FIL broken_mid;broken_mid.fail_at=2;FileSink c{&broken_mid,buf};
#ifdef NEGATIVE
    // Old direct writer has variable path length, so use the integrity oracle.
    assert(rejected>0&&direct>0);
#else
    assert(!c(input,1024));
    assert(rejected==0&&direct==0);
#endif
    std::cout<<"2048 all offsets/source alignments; mismatches "<<rejected
             <<"; sector-bypass writes "<<direct<<"; calls "<<calls<<"\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/"test.cpp";exe=Path(d)/"test"
    for mode,s in [("old",old),("new",current)]:
      src.write_text(pre+sink(s)+tail)
      for flags in (["-O2"],["-O1","-g","-fsanitize=undefined","-fno-sanitize-recover=all"]):
        subprocess.run(["g++","-std=c++17",*flags,*(["-DNEGATIVE"] if mode=="old" else []),str(src),"-o",str(exe)],check=True)
        print(mode,flush=True);subprocess.run([str(exe)],check=True)
