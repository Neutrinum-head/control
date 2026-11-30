#include "trace_wire.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun_trace;
int main(){
    unsigned n=0; uint8_t mem[capacity+16]; std::memset(mem,0xCC,sizeof(mem));
    clear(mem); Record r{7,{0,1,0xFFFFFFFFu,0x10000000u,5203,0x12345678u}},out{};
    for(unsigned i=0;i<slots;++i){
        assert(!read(mem,i,out));++n;
        assert(publish(mem,i,r));++n;
        assert(read(mem,i,out)&&out.event==r.event&&!std::memcmp(out.words,r.words,sizeof(r.words)));++n;
        assert(!publish(mem,i,r));++n;
        auto* p=mem+offset+i*slot_size;
        for(unsigned j=0;j<slot_size;++j)for(unsigned k=0;k<8;++k){
            p[j]^=uint8_t(1u<<k);assert(!read(mem,i,out));++n;p[j]^=uint8_t(1u<<k);
        }
        p[0]=0;assert(!read(mem,i,out));++n;p[0]=marker;
    }
    assert(!publish(mem,slots,r));++n;assert(!read(mem,slots,out));++n;
    for(unsigned i=0;i<offset;++i){assert(mem[i]==0xCC);++n;}
    for(unsigned i=capacity;i<sizeof(mem);++i){assert(mem[i]==0xCC);++n;}
    clear(mem);r.event=0;assert(!publish(mem,0,r));++n;
    for(unsigned i=0;i<slots;++i){assert(!read(mem,i,out));++n;}
    std::printf("F5A WIRE HOST PASS: %u checks\n",n);
}
