// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <initializer_list>
#include "rx_cycle.hpp"
#include "rf_lifecycle.hpp"
#define neptun_indicator reference
#include "g11/rx_cycle.hpp"
#undef neptun_indicator
namespace neptun_indicator::native_storage {constexpr unsigned channel_slots=6;}
namespace rc=neptun_indicator::rx_cycle;
struct ReceiverModel {
    enum class Mode {SpectrumAnalysis};
    Mode modulation()const{return Mode::SpectrumAnalysis;}
};
namespace portapack {ReceiverModel receiver_model;}
struct State {uint64_t cursor{};};
struct Gain {uint8_t lna,vga;};
template<class Config> struct Mock {
    struct Entry {
        struct Settings {struct Range {uint64_t start,stop;} range;bool audio;} settings;
        Config rf;
        bool amp,enabled;
        uint16_t settle_ms;
    } e[6]{};
    State states[6]{};
    unsigned n=6,enabled=63,reset_pending_=0;
    mutable unsigned visits=0,checks=0,searches=0;
    unsigned walks=0;
    bool preview_=false,reject=false;
    struct {unsigned next;bool owned,tuned;} session_{};
    struct {unsigned visited;unsigned pending(unsigned m){return m&~visited;}
        void clear(){visited=0;}} visit_round_{};
    struct {unsigned source,seen;void clear(){source=seen=0;}} reuse_{};
    bool clock_now(uint64_t& x){x=10;return true;}
    unsigned rx_count()const{return n;}
    const Entry& rx_entry(unsigned j)const{assert(j<n);return e[j];}
    const State& rx_state(unsigned j)const{assert(j<n);return states[j];}
    bool rx_enabled(unsigned j)const{++checks;return enabled&(1u<<j);}
    Gain applied_gain(unsigned j)const{return {8,uint8_t(e[j].amp?12:16)};}
    unsigned first_pending(unsigned j,unsigned count,uint8_t mask)const{
        ++searches;
        return rc::scan_round(j,count,mask,[](unsigned){return true;});
    }
    unsigned enabled_from(unsigned j){
        ++walks;
        for(unsigned k=0;k<n&&!rx_enabled(j);++k)if(++j==n)j=0;
        return j;
    }
};
namespace old {
namespace bp=reference::band_plan;
namespace rc=reference::rx_cycle;
struct Test: Mock<bp::Config>{
#include "base.inc"
};
}
namespace now {
namespace ns=neptun_indicator::native_storage;
namespace bp=neptun_indicator::band_plan;
struct D16: Mock<bp::Config>{
    uint8_t bank_divider_=2;
#include "d16.inc"
};
struct D18: Mock<bp::Config>{
    uint8_t bank_divider_=2;
#include "d18.inc"
};
struct D19: Mock<bp::Config>{
    uint8_t bank_divider_=2,live_mask_=0;
#include "d19.inc"
};
struct Test: Mock<bp::Config>{
    struct {uint8_t remaining=0;} zero_;
    uint8_t bank_divider_=2,live_mask_=0;
    bool uniform_band_=false;
    const Entry* rx_entries_=e;
    unsigned cleared=0;
    void clear_channel(unsigned i){cleared|=1u<<i;}
#include "opt.inc"
};
}
static unsigned rnd(){
    static uint32_t s=0xa330a78du;
    s^=s<<13;s^=s>>17;return s^=s<<5;
}
static unsigned before=0,after=0,promotions=0;
static unsigned compare(now::Test& b){
    for(unsigned i=0;i<b.n;++i)b.e[i].enabled=b.enabled&(1u<<i);
    assert(b.refresh_membership()==(now::bp::bank_rate(b.e,b.n,b.preview_)&3u));
    assert(b.live_mask_==(b.preview_?0:b.enabled));
    now::D18 prev;
    now::D19 prior;
    static_cast<Mock<now::bp::Config>&>(prior)=b;
    prior.bank_divider_=b.bank_divider_;
    prior.refresh_membership();
    static_cast<Mock<now::bp::Config>&>(prev)=b;
    prev.bank_divider_=b.bank_divider_;
    now::D16 d;
    static_cast<Mock<now::bp::Config>&>(d)=b;
    d.bank_divider_=b.bank_divider_;
    const auto v=b.visits;
    const auto x=d.nominate(),y=b.nominate();
    assert(prev.nominate()==y&&prev.visits>=b.visits);
    assert(prior.nominate()==y&&prior.visits==prev.visits);
    assert(prior.selected.center==b.selected.center&&prior.selected.rate==b.selected.rate);
    assert(prior.selected.width==b.selected.width&&prior.selected.whole==b.selected.whole);
    assert(prior.selected.slice.start==b.selected.slice.start&&prior.selected.slice.stop==b.selected.slice.stop);
    assert(prior.visit_round_.visited==b.visit_round_.visited&&prior.reuse_.source==b.reuse_.source);
    if(y<b.n)for(bool muted:{false,true})assert(b.solo_test(y,muted)==prior.solo_test(y,muted));
    assert(prev.checks>=b.checks&&prev.searches>=b.searches);
    assert(prev.reuse_.source==b.reuse_.source&&prev.reuse_.seen==b.reuse_.seen);
    assert(prev.visit_round_.visited==b.visit_round_.visited);
    assert(prev.selected.center==b.selected.center&&prev.selected.rate==b.selected.rate);
    assert(prev.selected.slice.start==b.selected.slice.start&&prev.selected.slice.stop==b.selected.slice.stop);
    assert(x==y&&d.visit_round_.visited==b.visit_round_.visited);
    assert(d.reuse_.source==b.reuse_.source&&d.reuse_.seen==b.reuse_.seen);
    assert(b.visits<=d.visits);
    before+=d.visits-v;after+=b.visits-v;
    const auto& g=d.selected;
    const auto& h=b.selected;
    assert(g.slice.start==h.slice.start&&g.slice.stop==h.slice.stop&&g.center==h.center);
    assert(g.rate==h.rate&&g.width==h.width&&g.whole==h.whole);
    return y;
}
namespace rfctl=neptun_indicator::rf_lifecycle;
namespace radio {
static unsigned trace;
static void set_fast_retune(bool on){trace=trace*10+(on?6:7);}
}
struct RadioMock {
    unsigned reads=0;
    uint64_t freq=2400000000ULL;
    uint32_t fs=20000000;
    uint8_t l=24,v=20;
    bool amp=false,failed=false,stuck=false;
    uint64_t target_frequency(){++reads;return freq;}
    unsigned sampling_rate(){++reads;return fs;}
    uint8_t lna(){++reads;return l;}
    uint8_t vga(){++reads;return v;}
    bool rf_amp(){++reads;return amp;}
    void set_sampling_rate(unsigned x){fs=x;radio::trace=10*radio::trace+1;}
    void set_rf_amp(bool x){amp=x;radio::trace=10*radio::trace+2;}
    void set_lna(uint8_t x){l=x;radio::trace=10*radio::trace+3;}
    void set_vga(uint8_t x){v=x;radio::trace=10*radio::trace+4;}
    void set_target_frequency(uint64_t x){if(!stuck)freq=x;radio::trace=10*radio::trace+5;}
    void fail_live(){failed=true;}
    void adjust(unsigned m,bool old){
        auto& rx=*this;
        const unsigned rate=m&1?5000000:20000000;
        const uint64_t center=m&2?4400000000ULL:2400000000ULL;
        const Gain g{uint8_t(m&4?8:24),uint8_t(m&8?10:20)};
        const struct {bool amp;} e{bool(m&16)};
        const auto actual=rfctl::matches(rx,center,rate,{g.lna,g.vga,e.amp});
        if(old){
#include "d18_rf.inc"
        }else{
#include "opt_rf.inc"
        }
    }
};
static void six(){
    now::Test cur;
    now::D18 prev;
    now::D19 prior;
    for(unsigned j=0;j<6;++j){
        cur.e[j].settings.range={2401000000ULL,2403000000ULL};
        cur.e[j].enabled=true;
        cur.e[j].rf={0,0,0};
    }
    static_cast<Mock<now::bp::Config>&>(prev)=cur;
    static_cast<Mock<now::bp::Config>&>(prior)=cur;
    prior.bank_divider_=0;
    prior.refresh_membership();
    cur.bank_divider_=prev.bank_divider_=0;
    cur.refresh_membership();
    cur.checks=0;
    for(unsigned i=0;i<6;++i){
        const unsigned mask=(1u<<i)-1;
        cur.visit_round_.visited=prev.visit_round_.visited=mask;
        cur.reuse_.source=prev.reuse_.source=i?1:0;
        cur.reuse_.seen=prev.reuse_.seen=mask;
        cur.session_.next=prev.session_.next=i?1:0;
        prior.visit_round_.visited=mask;prior.reuse_.source=i?1:0;
        prior.reuse_.seen=mask;prior.session_.next=cur.session_.next;
        assert(prior.nominate()==i);
        assert(cur.nominate()==i&&prev.nominate()==i);
    }
    assert(cur.checks==6&&prev.checks==42&&cur.searches==6&&prev.searches==11);
    assert(cur.uniform_band_&&cur.visits==6&&prior.visits==11&&prev.visits==11);
    std::printf("D20_SIX_GEOMETRY_PASS D19=%u D20=%u\n",prior.visits,cur.visits);
    std::printf("D19_ROUND_PASS checks=%u/%u searches=%u/%u\n",prev.checks,cur.checks,prev.searches,cur.searches);
    cur.preview_=true;
    cur.refresh_membership();
    assert(!cur.live_mask_);
    for(unsigned m=0;m<64;++m){
        RadioMock a,b;
        a.stuck=b.stuck=m&32;
        radio::trace=0;a.adjust(m,true);const auto trace=radio::trace;
        radio::trace=0;b.adjust(m,false);
        assert(trace==radio::trace&&a.freq==b.freq&&a.fs==b.fs&&a.l==b.l&&a.v==b.v&&a.amp==b.amp);
        assert(a.failed==b.failed&&a.failed==bool((m&32)&&(m&2)));
        assert((m&31)?a.reads==b.reads:(a.reads==12&&b.reads==7));
    }
    std::puts("D19_RF_PASS paths=64 unchanged_reads=12/7");
}
static void uniform_cases(){
    unsigned cases=0;
    for(unsigned mask=1;mask<64;++mask)for(unsigned visited=0;visited<64;++visited)
    for(unsigned start=0;start<6;++start)for(unsigned mode=0;mode<9;++mode){
        now::Test b;
        b.enabled=mask;b.session_.next=start;b.visit_round_.visited=visited;
        b.bank_divider_=mode%3;
        for(unsigned j=0;j<6;++j){
            auto& e=b.e[j];
            e.settings.range={5300000000ULL,5300900000ULL};
            e.rf={0,uint8_t(mode==1?j%3:0),0};
            e.amp=mode==2&&j%2;
            e.settings.audio=mode==3&&j%2;
            e.settle_ms=mode==4?j:1;
            if(mode==5&&j==2)e.settings.range.start-=1ULL<<32;
            if(mode==6&&j==3)e.settings.range.stop+=1;
        }
        b.reset_pending_=mode==7;
        b.reuse_.source=mode==8;b.reject=mode==8;
        compare(b);
        if(mode<4||mode>=7)assert(b.uniform_band_);
        if(mode==4&&rc::multiple_pending(mask))assert(!b.uniform_band_);
        ++cases;
    }
    std::printf("D20_D19_EQUIVALENCE_PASS cases=%u\n",cases);
}
int main(){
    uniform_cases();
    before=after=0;
    six();
    now::Test profile;
    profile.enabled=0;
    assert(compare(profile)==6&&profile.visits==0);
    const uint64_t lo8[]={2401000000ULL,2425000000ULL,2479000000ULL,2400000000ULL,2400000000ULL,2400000000ULL};
    for(unsigned j=0;j<6;++j){
        auto& e=profile.e[j];
        e.settings.range={lo8[j],lo8[j]+(j<3?2000000:100000000)};
        e.rf={0,0,0};
    }
    profile.bank_divider_=0;
    for(unsigned mask=1;mask<64;++mask)for(unsigned j=0;j<6;++j){
        if(!rc::multiple_pending(mask)||!(mask&(1u<<j)))continue;
        profile.enabled=mask;profile.session_.next=j;
        assert(compare(profile)==j);
    }
    assert(after<before);
    std::printf("D17_PROFILE8_GEOMETRY_CALLS D16=%u D17=%u\n",before,after);
    before=after=0;
    old::Test a;
    now::Test b;
    unsigned tiles=0;
    for(uint8_t r=0;r<3;++r)for(uint8_t dc=0;dc<3;++dc)for(uint8_t avg=0;avg<4;++avg){
        a.e[0].rf={r,dc,avg};b.e[0].rf={r,dc,avg};
        const uint64_t c=old::bp::max_width(a.e[0].rf);
        for(uint64_t lo:{0ULL,1ULL,624999ULL,4294967295ULL,6500000000ULL})
        for(uint64_t end:{uint64_t(1),c/256,c/2,c,2*c,3*c,uint64_t(7000000000ULL-lo)}){
            for(int delta=-1;delta<=1;++delta){
                const uint64_t hi=lo+end+delta;
                if(hi<=lo||hi>7000000000ULL)continue;
                a.e[0].settings.range={lo,hi};b.e[0].settings.range={lo,hi};
                const auto g=now::bp::effective_visit(hi-lo,b.e[0].rf,true);
                b.bank_divider_=now::bp::bank_rate(b.e,1,true)&3u;
                assert(b.bank_divider_==g.rate);
                uint64_t cursor=0;
                do{
                    const auto x=a.visit_geometry(0,cursor);
                    const auto y=b.visit_geometry(0,cursor);
                    assert(x.slice.start==y.slice.start&&x.slice.stop==y.slice.stop);
                    assert(x.center==y.center&&x.rate==y.rate&&x.width==y.width&&x.whole==y.whole);
                    assert(y.slice.start<y.slice.stop&&y.slice.stop<=hi);
                    cursor=x.slice.stop==hi?0:x.slice.stop;
                    ++tiles;
                }while(cursor);
            }
        }
    }
    unsigned checked=0;
    for(unsigned pattern=0;pattern<729;pattern++)for(unsigned mask=1;mask<64;mask++){
        unsigned v=pattern,expected=0,count=0;
        for(unsigned j=0;j<6;j++){
            auto& e=b.e[j];e.rf={uint8_t(v%3),uint8_t(pattern%3),0};v/=3;
            e.enabled=(mask>>j)&1;
            const uint64_t lo=2400000000ULL+j*10000000;
            e.settings.range={lo,lo+(j<3?2000000:100000000)};
            if(!e.enabled)continue;
            if(e.rf.rate>expected)expected=e.rf.rate;
            count++;
        }
        const auto result=now::bp::bank_rate(b.e,6,false);
        b.preview_=true;
        const auto calibration=b.refresh_membership();
        assert(b.zero_.remaining==mask&&b.live_mask_==(count==1?mask:0));
        b.preview_=false;
        const auto live=b.refresh_membership();
        assert(b.live_mask_==mask&&calibration==live&&live==(result&3u));
        if(count>1)assert(result==(expected|4));
        else{
            const auto& e=b.e[__builtin_ctz(mask)];
            assert(result==now::bp::effective_visit(e.settings.range.stop-e.settings.range.start,e.rf,true).rate);
        }
        b.bank_divider_=result&3u;
        for(unsigned j=0;j<6;j++)if(b.e[j].enabled){
            auto& e=b.e[j];
            const auto y=b.visit_geometry(j,0);
            assert(y.rate==(20000000u>>b.bank_divider_)&&b.bank_divider_>=e.rf.rate);
        }
        assert((now::bp::bank_rate(b.e,6,true)&4u)!=0);
        ++checked;
    }
    std::printf("D16_FS_GROUP_PASS %u\n",checked);
    for(auto& entry:b.e)entry.enabled=false;
    b.preview_=true;b.refresh_membership();
    assert(!b.zero_.remaining&&!b.live_mask_);
    b.preview_=false;
    std::printf("D25_ZERO_START_MASK_PASS %u plus empty\n",checked);
    unsigned transitions=0;
    b.session_.owned=true;
    for(unsigned mask=1;mask<64;++mask)for(unsigned bit=0;bit<6;++bit){
        for(unsigned j=0;j<6;j++){
            auto& e=b.e[j];e.rf={0,0,0};
            e.settings.range={2400000000ULL,2400000000ULL+(j<3?2000000:100000000)};
            e.enabled=(mask>>j)&1;
        }
        const auto rate=[](unsigned m){return m==1||m==2||m==4?2:0;};
        b.bank_divider_=rate(mask);
        b.e[bit].enabled=!b.e[bit].enabled;
        b.enabled=mask^(1u<<bit);
        b.session_.tuned=true;b.cleared=0;b.reset_pending_=0;
        b.invalidate_rx(bit);
        assert(b.live_mask_==b.enabled);
        const bool changed=rate(mask)!=rate(b.enabled);
        assert(!b.session_.tuned&&b.bank_divider_==rate(b.enabled));
        assert(b.cleared==(changed?b.enabled:0));
        assert(b.reset_pending_==(changed?b.enabled:b.enabled&(1u<<bit)));
        ++transitions;
    }
    std::printf("D16_LIVE_MASK_CHANGE_PASS %u\n",transitions);
    // Frozen nomination oracle uses 100 kHz candidates, all at 5 MS/s.
    b.bank_divider_=2;
    a.visits=b.visits=0;
    unsigned decisions=0;
    for(unsigned n=1;n<=6;++n)for(unsigned mask=1;mask<(1u<<n);++mask)
    for(unsigned visited=0;visited<(1u<<n);++visited)for(unsigned start=0;start<n;++start)
    for(unsigned mode=0;mode<12;++mode){
        a.n=b.n=n;a.enabled=b.enabled=mask;a.session_.next=b.session_.next=start;
        a.visit_round_.visited=b.visit_round_.visited=visited;
        a.reset_pending_=b.reset_pending_=mode==1;
        a.preview_=b.preview_=n==1&&mode==2;
        a.reuse_.source=b.reuse_.source=mode==3;
        a.reuse_.seen=b.reuse_.seen=rnd()&63;
        for(unsigned j=0;j<n;++j){
            const uint64_t lo=4400000000ULL+200000*(rnd()%4);
            const uint64_t width=mode==4||(mode>6&&rnd()%4==0)?35000000:100000;
            a.e[j].settings.range={lo,lo+width};b.e[j].settings.range={lo,lo+width};
            a.e[j].settings.audio=b.e[j].settings.audio=mode==5||(mode>6&&rnd()%4==0);
            a.states[j].cursor=b.states[j].cursor=width>15000000&&rnd()%2?lo+15000000:0;
            const uint8_t dc=uint8_t(rnd()%3);
            a.e[j].rf={0,dc,0};b.e[j].rf={0,dc,0};
            a.e[j].settle_ms=b.e[j].settle_ms=uint16_t(rnd()%201);
            a.e[j].amp=b.e[j].amp=rnd()%2;
        }
        const auto v0=a.visits,v1=b.visits;
        const auto x=a.nominate(),y=compare(b);
        assert(x==y&&a.visit_round_.visited==b.visit_round_.visited);
        assert(a.reuse_.source==b.reuse_.source&&a.reuse_.seen==b.reuse_.seen);
        assert(b.visits-v1<=a.visits-v0);
        ++decisions;
    }
    assert(after<before);
    std::printf("D17_NOMINATION_GEOMETRY_CALLS D16=%u D17=%u\n",before,after);
    for(unsigned mask=1;mask<64;++mask)for(unsigned j=0;j<6;++j)
    for(uint8_t rate=0;rate<3;++rate)for(unsigned mode=0;mode<8;++mode){
        now::Test c;
        c.enabled=mask;c.session_.next=j;c.bank_divider_=rate;
        c.reuse_.source=mode&1;c.reject=true;
        for(unsigned i=0;i<6;++i){
            auto& e=c.e[i];
            e.rf={rate,uint8_t((mode>>1)%3),0};
            const uint64_t lo=4300000000ULL+i*350000;
            e.settings.range={lo,lo+100000+(mode==6?i:0)};
            e.settle_ms=i+1;
        }
        const auto anchor=c.first_pending(j,6,mask);
        if(compare(c)!=anchor)++promotions;
    }
    assert(promotions);
    std::printf("D17_PROMOTIONS_PASS %u\n",promotions);
    assert(b.visits<a.visits&&b.walks<a.walks);
    std::printf("G11_SCAN_PASS tiles=%u nominations=%u geometry=%u/%u walks=%u/%u\n",
        tiles,decisions,a.visits,b.visits,a.walks,b.walks);
}
