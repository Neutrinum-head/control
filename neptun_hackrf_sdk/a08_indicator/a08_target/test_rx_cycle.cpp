// SPDX-License-Identifier: GPL-2.0-or-later
#include "rx_cycle.hpp"
#include "rf_lifecycle.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace neptun_indicator::rx_cycle;
static void group_order(){
    constexpr unsigned N=6;
    for(unsigned mask=1;mask<64;++mask){
        for(unsigned origin=0;origin<N;++origin){
            // Exhaustively compare selection against a circular reference,
            // including disabled slots and previously retired visits.
            for(unsigned seen=0;seen<64;++seen){
                VisitRound round{uint8_t(seen)};
                const auto pending=round.pending(uint8_t(mask));
                unsigned expected=N;
                for(unsigned i=0;i<N;++i){
                    const auto j=(origin+i)%N;
                    if((mask&~seen)&(1u<<j)){expected=j;break;}
                }
                assert(scan_round(origin,N,pending,[](unsigned){return true;})==expected);
            }
        }
    }
    auto verify=[](bool expire){
        constexpr unsigned count=6;
        constexpr unsigned all=63;
        // Interleaved A/B/C windows, same applied RF within each pair.
        const unsigned groups[]{0,1,2,0,1,2};
        VisitRound round;
        ReuseGroup cache;
        unsigned anchor=0, physical=0, shared=0, source=count;
        uint64_t now=100000;
        for(unsigned repeat=0;repeat<5;++repeat){
            for(unsigned i=0;i<count;++i){
                const auto pending=round.pending(all);
                const uint64_t tick=expire?now+20001:now;
                unsigned j=scan_round(anchor,count,pending,[&](unsigned x){
                    return source<count&&groups[x]==groups[source]&&cache.fresh(x,tick,25000);
                });
                if(j<count){cache.mark(j);++shared;}
                else{
                    j=scan_round(anchor,count,pending,[](unsigned){return true;});
                    assert(j<count);source=j;anchor=(j+1)%count;++physical;
                    cache.begin({},j,now);cache.source=physical;
                }
                assert(pending&(1u<<j));
                round.mark(j);
            }
            assert(!round.pending(all));
            round.clear();cache.clear();source=count;
        }
        assert(physical==(expire?30u:15u)&&shared==(expire?0u:15u));
    };
    verify(false);
    verify(true);
    VisitRound pending{};
    assert(scan_round(1,6,pending.pending(63),[](unsigned j){return j==3;})==3);
    // An unretired candidate cannot consume its visit. Physical fallback
    // starts from the same cursor after the source is rejected.
    assert(scan_round(1,6,pending.pending(63),[](unsigned){return true;})==1);
}
static void scan_turn_order(){
    constexpr unsigned count=6;
    unsigned cases=0;
    for(unsigned mask=1;mask<64;++mask){
        for(unsigned j=0;j<count;++j){
            if(!(mask&(1u<<j)))continue;
            const unsigned next=scan_round((j+1)%count,count,uint8_t(mask),[](unsigned){return true;});
            const bool only=next==j;
            assert(only==(mask==(1u<<j)));
            for(unsigned f=0;f<4;++f){
                const bool solo=f&1,muted=f&2;
                const bool early=scan_same_turn(only,solo,muted);
                assert(early==(mask==(1u<<j)&&!solo&&muted));
                if(!only)assert(!early&&next!=j);
                ++cases;
            }
        }
        // No active peer may monopolize a round even when every segment
        // would otherwise qualify for the early SCAN preparation.
        unsigned origin=scan_round(0,count,uint8_t(mask),[](unsigned){return true;});
        VisitRound round;
        unsigned visits=0;
        while(round.pending(uint8_t(mask))){
            const auto j=scan_round(origin,count,round.pending(uint8_t(mask)),[](unsigned){return true;});
            assert(j<count);
            const auto next=scan_round((j+1)%count,count,uint8_t(mask),[](unsigned){return true;});
            if(group_popcount(uint8_t(mask))>1)assert(!scan_same_turn(next==j,false,true));
            round.mark(j);origin=(j+1)%count;++visits;
        }
        assert(visits==group_popcount(uint8_t(mask)));
        ++cases;
    }
    std::printf("SCAN_SAME_TURN_HOST_PASS cases=%u\n",cases);
}
static void membership_restart(){
    constexpr unsigned count=6;
    unsigned cases=0;
    for(unsigned before=0;before<64;++before){
        for(unsigned slot=0;slot<count;++slot){
            const uint8_t after=uint8_t(before^(1u<<slot));
            VisitRound round{uint8_t(before)};
            round.clear(); // same drain + reset as a live membership edit
            auto origin=slot;
            unsigned visits=0;
            while(round.pending(after)){
                const auto next=scan_round(origin,count,round.pending(after),[](unsigned){return true;});
                assert(next<count&&(after&(1u<<next)));
                if(!visits&&(after&(1u<<slot)))assert(next==slot);
                round.mark(next);origin=(next+1)%count;++visits;
            }
            assert(visits==group_popcount(after));
            ++cases;
        }
    }
    printf("SCAN_MEMBERSHIP_RESTART_HOST_PASS cases=%u\n",cases);
}
static void efficient_groups(){
    GroupOffer offers[6]{
        {100000000,200000,5000000,0,20},{101100000,200000,5000000,0,20},
        {102200000,200000,5000000,0,20},{130000000,200000,5000000,0,20},
        {130500000,200000,5000000,0,20},{160000000,200000,5000000,0,20}};
    assert(group_coverage(offers,6,63,0)==3);
    assert(group_coverage(offers,6,63,1)==7);
    assert(group_leader(offers,6,63,0)==1);
    assert(group_leader(offers,6,63,2)==1);
    assert(group_leader(offers,6,63,3)==3);
    assert(group_leader(offers,6,63,5)==5);
#if !defined(NEPTUN_RF_CAL_ROLE)
    int32_t wide_offset=1;
    assert(covers(100000000,100000000,20000000,15000000,wide_offset)&&wide_offset==0);
    assert(!covers(100000000,100000001,20000000,15000000,wide_offset));
    assert(!covers(100000000,99999999,20000000,15000000,wide_offset));
    assert(!covers(100000000,100000000,20000000,15000001,wide_offset));
    const GroupOffer wide_offers[3]{{100000000,15000000,20000000,0,20},
        {100000000,15000000,20000000,0,20},{101000000,15000000,20000000,0,20}};
    assert(group_coverage(wide_offers,3,7,0)==3&&group_coverage(wide_offers,3,7,2)==4);
#endif
    // Different analog contexts, sample rates, offset and settle may not be grouped.
    for(unsigned k=0;k<4;++k){
        auto saved=offers[1];
        if(k==0)offers[1].analog=1u<<8;
        if(k==1)offers[1].rate=10000000;
        if(k==2)offers[1].analog=2;
        if(k==3)offers[1].settle=5;
        assert(group_leader(offers,6,63,0)==0);
        offers[1]=saved;
    }
    unsigned cases=0;
    for(unsigned mask=1;mask<64;++mask)for(unsigned a=0;a<6;++a){
        auto chosen=group_leader(offers,6,mask,a);
        if(mask&(1u<<a)){
            auto old=group_coverage(offers,6,mask,a);
            auto now=group_coverage(offers,6,mask,chosen);
            assert((now&old)==old&&(mask&(1u<<chosen)));
        }else assert(chosen==a);
        ++cases;
    }
    std::printf("A09_GROUP_NOMINATION_HOST_PASS cases=%u\n",cases);
}
struct TuneMock {
    uint64_t center=100000000,applied=100000000;uint32_t rate=5000000;
    unsigned tunes=0;
    uint8_t lna()const{return 16;}uint8_t vga()const{return 16;}bool rf_amp()const{return false;}
    void set_lna(uint8_t){}void set_vga(uint8_t){}void set_rf_amp(bool){}
    uint64_t target_frequency()const{return center;}uint32_t sampling_rate()const{return rate;}
    void set_sampling_rate(uint32_t r){rate=r;applied=center;++tunes;}
    void set_target_frequency(uint64_t f){center=applied=f;++tunes;}
};
static void stock_retune_test(){
    namespace rf=neptun_indicator::rf_lifecycle;
    for(auto r:{5000000u,10000000u,20000000u})for(auto f:{100000000ULL,101000000ULL}){
        TuneMock m;
        assert(rf::retune(m,f,r,{16,16,false}));
        assert(m.center==f&&m.applied==f&&m.rate==r);
        assert(m.tunes==unsigned(r!=5000000)+unsigned(f!=100000000));
    }
    std::puts("A09_STOCK_RETUNE_MODEL_HOST_PASS cases=6");
}
struct RateMock {
    struct Settings { uint32_t sampling_rate=5000000; } settings_;
    uint64_t center=100000000,applied=100000000;
    unsigned tunes=0;
    Settings& settings(){return settings_;}
    uint32_t sampling_rate()const{return settings_.sampling_rate;}
    uint64_t target_frequency()const{return center;}
    void set_sampling_rate(uint32_t r){settings_.sampling_rate=r;applied=center;++tunes;}
    void set_target_frequency(uint64_t f){center=applied=f;++tunes;}
};
struct ClockMock {
    uint32_t rate=5000000;
    unsigned writes=0;
    bool reject=false;
    uint32_t get_sampling_frequency()const{return rate;}
    void set_sampling_frequency(uint32_t r,bool tx){assert(!tx);++writes;if(!reject)rate=r;}
};
static void public_clock_test(){
    namespace rf=neptun_indicator::rf_lifecycle;
    unsigned cases=0;
    for(bool allow:{false,true})for(bool coherent:{false,true})
    for(auto r:{5000000u,10000000u,20000000u})for(auto f:{100000000ULL,101000000ULL}){
        RateMock m;ClockMock c;if(!coherent)c.rate=10000000;
        const bool combined=allow&&coherent&&r!=5000000&&f!=100000000;
        assert(rf::rate_before_target(m,c,f,r,allow));
        if(m.target_frequency()!=f)m.set_target_frequency(f);
        assert(m.sampling_rate()==r&&m.target_frequency()==f&&m.applied==f);
        assert(c.writes==unsigned(combined));
        assert(m.tunes==unsigned(r!=5000000&&!combined)+unsigned(f!=100000000));
        ++cases;
    }
    RateMock m;ClockMock c;c.reject=true;
    assert(!rf::rate_before_target(m,c,101000000,10000000,true));
    assert(m.tunes==0&&c.writes==1);
    std::printf("A09_PUBLIC_CLOCK_MODEL_HOST_PASS cases=%u\n",cases+1);
}
int main(){
    public_clock_test();
    group_order();
    scan_turn_order();
    membership_restart();
    efficient_groups();
    stock_retune_test();
    for(unsigned mask=0;mask<32;++mask)
        assert(solo_pair(mask&1,mask&2,mask&4,mask&8,mask&16)==(mask==31));
    Cycle c;Deferred m4;
    assert(c.stop()&&m4.idle());
    assert(!c.issue({},0,10)&&!c.issue({1,1},0,0)&&!c.issue({1,1},0,0x80000000u));
    unsigned published=0,discarded=0;
    for(uint32_t i=1;i<=100000;++i){
        const Token t{0x10001ULL+i/1000,i};
        const uint32_t now=0xffff0000u+i*17u;
        assert(c.issue(t,now,1000)&&m4.queue());
        assert(!c.issue(t,now,1000)&&!m4.queue());
        assert(!c.wake(uint16_t(t.epoch),i-1));
        assert(c.wake(uint16_t(t.epoch),i));
        assert(c.retire({t.epoch+65536,i},true)==Result::Ignore);
        assert(!c.expired(now+999));
        const bool stop=(i%3)==0;
        if(stop){assert(!c.stop()&&!c.stop());}
        assert(m4.claim()&&!m4.claim()&&m4.finish(true)&&!m4.finish(true));
        const auto result=c.retire(t,true);
        assert(result==(stop?Result::Discard:Result::Publish));
        if(stop)++discarded;else ++published;
        assert(c.retire(t,true)==Result::Ignore&&c.stop()&&m4.idle());
    }
    assert(c.issue({2,1},0xfffffff0u,32));
    assert(!c.expired(15)&&c.expired(16)&&!c.issue({2,2},16,32));
    assert(!c.reset(false)&&c.reset(true));
    assert(c.issue({3,1},0,100)&&!c.reset(true));
    assert(c.retire({3,1},false)==Result::Fault&&!c.stop()&&c.reset(true));
    assert(m4.queue()&&m4.claim()&&!m4.finish(false)&&!m4.queue());
    unsigned timing=0;
    for(uint32_t settle=5;settle<=200;++settle){
        for(uint32_t elapsed=0;elapsed<=250;++elapsed){
            const uint32_t start=0xffffff80u;
            assert(settle_remaining(start+elapsed,start,settle)==(elapsed>=settle?0:settle-elapsed));
            ++timing;
        }
    }
    // The actual finite IRQ latch: no lost early notification, duplicate
    // callback or TC+error in one IRQ may signal twice. Reset occurs only
    // on a new physically retired transaction, never from a competing ISR.
    unsigned irq_cases=0;
    for(unsigned length=1;length<=8;++length){
        for(unsigned pattern=0;pattern<(1u<<length);++pattern){
            volatile bool done=false,error=false;
            bool want_done=false,want_error=false;
            unsigned signals=0;
            for(unsigned i=0;i<length;++i){
                const bool failed=(pattern>>i)&1u;
                if(failed)want_error=true;else want_done=true;
                terminal_irq(done,error,failed,[&]{assert(done||error);++signals;});
                assert(done==want_done&&error==want_error&&signals==1);
            }
            ++irq_cases;
        }
    }
    std::printf("A09_RX_IRQ_LATCH_HOST_PASS cases=%u\n",irq_cases);
    unsigned pair_cases=0;
    for(unsigned blocks:{1u,2u,4u,8u}){
        Pair p;
        assert(!p.arm(2)&&p.arm(0)&&!p.arm(1)&&p.pending());
        for(unsigned k=0;k<blocks;++k){
            const unsigned slot=k&1u;
            assert(!p.retire(true,false)&&p.pending()&&!p.take(slot));
            assert(p.retire(true,true)&&!p.pending());
            assert(!p.arm(slot^1u)&&p.take(slot)&&!p.take(slot)&&!p.arm(slot));
            if(k+1<blocks)assert(p.arm(slot^1u)&&!p.arm(slot));
            assert(!p.release(slot^1u)&&p.release(slot)&&!p.release(slot));
            ++pair_cases;
        }
        assert(!p.pending()&&p.arm(0)&&p.retire(false,true)&&!p.take(0)&&p.arm(1));
        assert(p.retire(false,true)&&!p.pending());
    }
    // Abort with DSP and DMA owners live. No reuse on uncertain quiet.
    {
        Pair p;assert(p.arm(0)&&p.retire(true,true)&&p.take(0)&&p.arm(1));
        assert(!p.retire(false,false)&&p.pending()&&!p.arm(0));
        assert(p.retire(false,true)&&!p.take(1)&&p.release(0)&&p.arm(1));
        assert(p.retire(false,true));
    }
    const ReuseKey key{99900000,100100000,5000000,12000000,0x00200800};
    // A consumer arriving later cannot cure insufficient source settle.
    // Include a wrapped tick counter and the exact threshold at capture.
    for(unsigned elapsed=0;elapsed<=200;++elapsed){
        const uint32_t tuned=0xfffffff8u,now=tuned+elapsed;
        const auto delay=settle_remaining(now,tuned,5);
        ReuseGroup g;g.begin(key,0,100000,uint32_t(now-tuned)+delay);g.source=1;
        for(unsigned need=5;need<=200;++need)
            assert(g.eligible(key,1,120000,20000,need)==(need<=5||elapsed>=need));
        assert(!g.eligible(key,1,120001,20001,5));
        g.clear();assert(!g.fresh(1,100000,20000));
    }
    unsigned reuse_cases=0;
    for(unsigned first=0;first<6;++first){
        ReuseGroup g;g.begin(key,first,100000);
        assert(!g.eligible(key,(first+1)%6,100000,1000000));
        g.source=7;
        assert(!g.eligible(key,first,100000,1000000));
        for(unsigned off=1;off<6;++off){
            const unsigned j=(first+off)%6;
            assert(g.eligible(key,j,120000,20000));
            assert(!g.eligible(key,j,120001,1000000));
            assert(!g.eligible(key,j,99999,1000000));
            assert(!g.eligible(key,j,100001,0));
            assert(!g.eligible(key,j,100002,1));
            assert(!g.eligible(key,8,100000,1000000));
            for(unsigned field=0;field<5;++field){
                auto other=key;
                if(field==0)++other.lo;else if(field==1)++other.hi;
                else if(field==2)other.rate*=2;else if(field==3)++other.bandwidth;else other.analog^=0x100;
                assert(!g.eligible(other,j,100000,1000000));++reuse_cases;
            }
            g.mark(j);assert(!g.eligible(key,j,100000,1000000));
            assert(g.source==7&&g.oldest==100000);
        }
        g.clear();assert(!g.eligible(key,0,100000,1000000));
    }
    std::printf("A09_BOUNDED_PAIR_REUSE_HOST_PASS pair=%u key_negatives=%u\n",pair_cases,reuse_cases);
    // Shared IQ admission checks the full selected filter region, not
    // just its center. Identical center and different widths are allowed.
    unsigned geometry_cases=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        constexpr uint64_t center=100000000;
        int32_t offset=0;
        for(uint32_t width:{rate/64,rate/32,rate/8,rate/2}){
            const uint32_t room=rate/4-(width+1)/2;
            for(int sign:{-1,1}){
                const auto mid=uint64_t(int64_t(center)+int64_t(sign)*room);
                const auto lo=mid-width/2;
                assert(iq_offset(center,lo,lo+width,rate,width,offset));
                assert(offset==int32_t(int64_t(sign)*room));
                const auto outside=uint64_t(int64_t(mid)+sign)-width/2;
                assert(!iq_offset(center,outside,outside+width,rate,width,offset));
                geometry_cases+=2;
            }
        }
        assert(!iq_offset(center,center,center,rate,rate/32,offset));
        assert(!iq_offset(center,center,center+rate/4,rate,rate/32,offset));
        assert(!iq_offset(center,center,center+rate,rate,rate,offset));
        assert(!iq_offset(center,center,center+1,rate,1,offset));
        assert(!iq_offset(center,center,center+rate/32,rate+1,rate/32,offset));
        assert(!iq_offset(center,7000000000ULL,7000000001ULL,rate,rate/32,offset));
        geometry_cases+=6;
    }
    for(unsigned delay=0;delay<=200;++delay){
        assert(capture_oldest(100000,delay)==100000u+(delay>1?(delay-1)*1000u:0));
    }
    assert(capture_oldest(UINT64_MAX,20)==UINT64_MAX);
    std::printf("A09R_IQ_GEOMETRY_HOST_PASS cases=%u settle_bounds=202\n",geometry_cases);
    std::printf("RX_CYCLE_HOST_PASS published=%u discarded=%u timing=%u\n",published,discarded,timing);
}
