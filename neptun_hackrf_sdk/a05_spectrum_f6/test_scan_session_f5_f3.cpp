// SPDX-License-Identifier: GPL-2.0-or-later
#include "scan_session_f5_f3.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace neptun_scan;
int main(){
    unsigned cases=0;
    constexpr uint32_t budget=12500; // 200 MHz, 62.5 us
    assert(copy_window(100000,99999,7,budget));
    assert(copy_window(100000,87501,7,budget));
    assert(!copy_window(100000,87500,7,budget));
    assert(!copy_window(100000,100000,7,budget));
    assert(!copy_window(100,199900,7,budget));
    assert(!copy_window(100000,99999,0x10007,budget));
    assert(!copy_window(100000,99999,5,budget));
    assert(!copy_window(100000,99999,3,budget));
    std::puts("F4-F2 SysTick bounded copy guard HOST PASS");
    for(unsigned n:{1u,2u,4u,8u})for(unsigned m:{1u,2u,4u,8u}){
        Scheduler s;Token a{},b{};
        assert(s.start(1));assert(!s.start(2));assert(!s.arm(2,1,n));assert(!s.arm(1,2,n));
        assert(s.arm(1,1,n));assert(!s.arm(1,2,m));
        for(unsigned i=0;i<n;++i){
            assert(s.begin_copy(a));assert(!s.begin_copy(b));
            auto stale=a;stale.epoch=2;assert(!s.finish_copy(stale,true));
            const auto previous=a;
            assert(s.finish_copy(a,false)); // discard incoherent ring copy
            assert(s.begin_copy(a)&&a.block==i&&a.attempt!=previous.attempt);
            assert(!s.finish_copy(previous,true)); // stale completion from rejected copy
            assert(s.finish_copy(a,true));
            assert(s.take_dsp(a));assert(!s.take_dsp(b));
            if(i+1==n){
                assert(s.captured_seq==1);assert(s.arm(1,2,m));
                assert(s.begin_copy(b)&&b.slot!=a.slot&&b.seq==2);
                assert(s.finish_copy(b,true)); // next RF tile captured during old DSP
            }
            assert(s.finish_dsp(a,true));
        }
        assert(s.result_seq==1&&!s.take_dsp(a));
        assert(!s.acknowledge(1,2)&&!s.acknowledge(2,1));
        assert(s.acknowledge(1,1));
        assert(s.take_dsp(a)&&a.seq==2&&a.block==0);assert(s.finish_dsp(a,true));
        for(unsigned i=1;i<m;++i){
            assert(s.begin_copy(a)&&a.seq==2&&a.block==i);
            assert(s.finish_copy(a,true));assert(s.take_dsp(a));assert(s.finish_dsp(a,true));
        }
        assert(s.result_seq==2&&s.acknowledge(1,2));
        assert(s.stop(1));assert(!s.confirm_stop(1,{true,true,true,true,false}));
        assert(s.confirm_stop(1,{true,true,true,true,true}));
        assert(!s.start(1));assert(s.start(2));
        assert(!s.finish_copy(a,true)&&!s.finish_dsp(a,true));
        ++cases;
    }
    // Every order of two in-flight owners and STOP evidence combinations.
    for(unsigned mask=0;mask<32;++mask)for(bool order:{false,true}){
        Scheduler s;Token a{},b{};
        assert(s.start(1)&&s.arm(1,1,1)&&s.begin_copy(a)&&s.finish_copy(a,true)&&s.take_dsp(a));
        assert(s.arm(1,2,1)&&s.begin_copy(b));
        assert(s.stop(1));assert(!s.arm(1,3,1)&&!s.take_dsp(a)&&!s.begin_copy(a));
        const StopEvidence e{bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16)};
        assert(!s.confirm_stop(1,e));
        if(order){assert(s.finish_copy(b,true));assert(!s.confirm_stop(1,e));assert(s.finish_dsp(a,true));}
        else{assert(s.finish_dsp(a,true));assert(!s.confirm_stop(1,e));assert(s.finish_copy(b,true));}
        assert(s.confirm_stop(1,e)==(mask==31));++cases;
    }
    // Both slots full; the producer cannot overwrite either.
    {Scheduler s;Token a{},b{},c{};assert(s.start(1)&&s.arm(1,1,4));
     assert(s.begin_copy(a)&&s.finish_copy(a,true)&&s.begin_copy(b)&&s.finish_copy(b,true));
     assert(!s.begin_copy(c));assert(s.take_dsp(a)&&s.finish_dsp(a,true));
     assert(s.begin_copy(c)&&c.block==2&&c.slot==a.slot);++cases;}
    // Sticky fault: a failed DSP must not be represented as a clean STOP.
    {Scheduler s;Token a{};assert(s.start(1)&&s.arm(1,1,1)&&s.begin_copy(a)&&s.finish_copy(a,true)&&s.take_dsp(a));
     assert(!s.finish_dsp(a,false)&&s.phase==Phase::Fault);
     assert(!s.stop(1)&&!s.confirm_stop(1,{true,true,true,true,true})&&!s.start(2));++cases;}
    // Speculative capture fails or becomes stale; current DSP remains owned.
    for(bool success:{false,true}){
        Scheduler s;Token a{},b{};
        assert(s.start(1)&&s.arm(1,1,1)&&s.begin_copy(a)&&s.finish_copy(a,true)&&s.take_dsp(a));
        assert(s.arm(1,2,1)&&s.begin_copy(b)&&s.finish_copy(b,success));
        if(!success)assert(s.cancel_empty(2));
        assert(s.finish_dsp(a,true)&&s.acknowledge(1,1));
        if(success)assert(s.discard_prefetch(2));
        assert(s.arm(1,2,1)&&s.begin_copy(b)&&s.finish_copy(b,true)&&s.take_dsp(b)&&s.finish_dsp(b,true));
        assert(s.result_seq==2);++cases;
    }
    std::printf("F5-F3/F4 SESSION CONTRACT HOST PASS: %u scenarios\n",cases);
}
