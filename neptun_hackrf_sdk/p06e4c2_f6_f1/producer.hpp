#pragma once
#include "trace_wire.hpp"
namespace neptun_producer {
// Fixed milestones: each slot written at most once by the tick hook.
struct Producer {
    uint32_t last{0}, hooks{0}, seen{0};
    uint8_t emitted{0};
    bool pending(unsigned slot) const {return !(emitted&(1u<<slot));}
    template<class IO> void mark(IO& io,unsigned slot,uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t e,uint32_t f){
        const unsigned bit=1u<<slot;
        if(emitted&bit)return;
        emitted|=static_cast<uint8_t>(bit);
        const neptun_trace::Record rec{static_cast<uint8_t>(slot+1),{a,b,c,d,e,f}};
        io.emit(slot,rec);
    }
    template<class IO> void tick(IO& io){
        ++hooks;
        const auto mode=io.mode();
        if(pending(1))mark(io,1,io.now(),hooks,mode,io.ready(),0,0);
        if(mode==0)return;
        ++seen;
        if(pending(2))mark(io,2,io.now(),hooks,mode,last,seen,io.ready());
        // Preserve time eligibility; use verified TCB identity/state
        // instead of the unsafe absolute idle threshold.
        if((io.now()-last)<io.period())return;
        uint32_t idle=UINT32_MAX;
        const bool idle_valid=io.idle(idle);
        if(pending(3))mark(io,3,io.now(),idle,last,hooks,seen,mode);
        if(!idle_valid)return;
        last=io.now();
        if(mode==1){
            if(pending(4))mark(io,4,last,idle,hooks,seen,mode,0);
            uint32_t cpu=0;
            if(!io.cpu(idle,cpu))return;
            if(pending(5))mark(io,5,io.now(),cpu,idle,hooks,seen,0);
            const auto stack=io.stack();
            if(pending(6))mark(io,6,io.now(),stack,cpu,idle,hooks,seen);
            const auto core=io.core();
            io.store(cpu,stack,core);
            if(pending(7))mark(io,7,io.now(),core,stack,cpu,hooks,seen);
        }else if(mode==2){io.zero_cpu();}
    }
};
inline bool empty(const volatile uint8_t* b){
    for(unsigned i=0;i<neptun_trace::slots;++i){
        if(b[neptun_trace::offset+i*neptun_trace::slot_size]!=0)return false;
    }
    return true;
}
}
