#include "producer.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun_producer;
struct Mock {
    uint8_t mem[512]{};
    uint32_t t=0,m=0,i=0,calls=0,stored=0,zero=0;
    uint32_t now(){return t;} uint32_t mode(){return m;}
    uint32_t ready(){return 1;} uint32_t period(){return 1000;}
    uint32_t idle(){return i;}
    uint32_t cpu(){assert(calls++%3==0);return 2;}
    uint32_t stack(){assert(calls++%3==1);return 960;}
    uint32_t core(){assert(calls++%3==2);return 125000;}
    void store(uint32_t c,uint32_t s,uint32_t h){assert(c==2&&s==960&&h==125000);++stored;}
    void zero_cpu(){++zero;}
    void emit(unsigned s,const neptun_trace::Record& r){assert(neptun_trace::publish(mem,s,r));}
    bool has(unsigned s){neptun_trace::Record r{};return neptun_trace::read(mem,s,r)&&r.event==s+1;}
};
int main(){
    unsigned n=0;
    for(unsigned mode=0;mode<4;++mode)for(unsigned time=0;time<3;++time)for(unsigned guard=0;guard<3;++guard){
        Mock io; Producer p;io.m=mode;io.t=time==0?999:time==1?1000:1001;io.i=guard==0?0:guard==1?0x10000000u:0x10000001u;
        assert(empty(io.mem));++n;
        p.tick(io);assert(io.has(1)&&!empty(io.mem));++n;
        assert(io.has(2)==(mode!=0));++n;
        const bool eligible=mode!=0&&time!=0;
        assert(io.has(3)==eligible);++n;
        const bool compute=eligible&&guard!=2&&mode==1;
        for(unsigned slot=4;slot<8;++slot){assert(io.has(slot)==compute);++n;}
        assert(io.stored==unsigned(compute)&&io.calls==3*unsigned(compute));++n;
        assert(io.zero==unsigned(eligible&&guard!=2&&mode==2));++n;
        auto before=p.emitted;p.tick(io);assert(p.emitted==before);++n;
        assert(io.stored==unsigned(compute));++n;
    }
    Mock startup;Producer first;first.mark(startup,0,10,0,0,1000,0,0);assert(startup.has(0)&&!empty(startup.mem));++n;
    first.mark(startup,0,20,0,0,1000,0,0);neptun_trace::Record initial{};assert(neptun_trace::read(startup.mem,0,initial)&&initial.words[0]==10);++n;
    Mock io;Producer p;io.m=1;io.t=1000;io.i=0x10000001u;p.tick(io);
    neptun_trace::Record r{};assert(neptun_trace::read(io.mem,3,r)&&r.words[1]==0x10000001u);++n;
    io.t=2000;io.i=10;p.tick(io);assert(io.stored==1&&io.has(7));++n;
    assert(neptun_trace::read(io.mem,3,r)&&r.words[1]==0x10000001u);++n;
    io.t=3000;p.tick(io);assert(io.stored==2&&p.hooks==3&&p.seen==3);++n;
    assert(neptun_trace::read(io.mem,7,r)&&r.words[0]==2000&&r.words[1]==125000);++n;
    for(unsigned k=0;k<8;++k){Mock dirty;dirty.mem[256+k*32]=1;assert(!empty(dirty.mem));++n;}
    std::printf("F5B PRODUCER HOST PASS: %u checks\n",n);
}
