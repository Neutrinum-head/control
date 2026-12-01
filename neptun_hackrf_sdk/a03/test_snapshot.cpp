#include "snapshot.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace neptun_snapshot;
static void put(uint8_t* p,uint64_t n,unsigned count){for(unsigned i=0;i<count;++i)p[i]=uint8_t(n>>(8*i));}
static void seal(std::vector<uint8_t>& v){put(v.data()+v.size()-4,checksum(v.data(),v.size()-4),4);}
int main(){
    neptun_profile::Profile p{};
    unsigned checks=0;
    for(unsigned count=1;count<=8;++count){
        p.count=count;std::vector<uint8_t> v(size_for(count),0);
        v[0]='N';v[1]='S';v[2]='P';v[3]='1';v[4]=uint8_t(count);
        for(unsigned i=0;i<count;++i){p.bands[i].start=1000u*i;p.bands[i].stop=1000u*i+500;auto* q=v.data()+header+i*record;put(q,p.bands[i].start,8);put(q+8,p.bands[i].stop,8);q[16+i]=80;}
        seal(v);assert(validate(v.data(),v.size(),p));++checks;
        for(size_t n=0;n<v.size();++n){assert(!validate(v.data(),n,p));++checks;}
        for(size_t n=0;n<v.size();++n){v[n]^=1;assert(!validate(v.data(),v.size(),p));v[n]^=1;++checks;}
        v[header+16]=81;seal(v);assert(!validate(v.data(),v.size(),p));++checks;v[header+16]=80;seal(v);
        ++p.bands[0].start;assert(!validate(v.data(),v.size(),p));++checks;--p.bands[0].start;
        assert(validate(v.data(),v.size(),p));++checks;
    }
    std::printf("A03 SNAPSHOT HOST PASS: %u cases\n",checks);
}
