// SPDX-License-Identifier: GPL-2.0-or-later
#include "local_format.hpp"
#include "menu_routes.hpp"
#include "scale_calibration.hpp"
#include <climits>
#include "band_plan.hpp"
#include "widget_layout.hpp"
#include "rf_lifecycle.hpp"
#include "channel_readout.hpp"
#include "visual_peak.hpp"
#include "gain_step.hpp"
#include "auto_range.hpp"
#include "input_calibration.hpp"
#include "adaptive_noise.hpp"
#include "meter_render.hpp"
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <initializer_list>
struct RfMock {
    enum class Mode:uint8_t { Other, SpectrumAnalysis };
    int64_t center=100000000;uint32_t rate=10000000,bw=8000000;
    uint8_t lg=24,vg=32;bool amp=true,ignore_center=false,ignore_rate=false,enabled=false;
    Mode mode=Mode::Other;
    char trace[64]{};unsigned count{};
    void note(char c){if(count<sizeof(trace)-1){trace[count++]=c;trace[count]=0;}}
    void reset(){count=0;trace[0]=0;}
    int64_t target_frequency()const{return center;}
    uint32_t sampling_rate()const{return rate;}
    uint32_t baseband_bandwidth()const{return bw;}
    Mode modulation()const{return mode;}
    uint8_t lna()const{return lg;}uint8_t vga()const{return vg;}bool rf_amp()const{return amp;}
    void set_target_frequency(int64_t x){note('F');if(!ignore_center)center=x;}
    void set_sampling_rate(uint32_t x){note('R');if(!ignore_rate)rate=x;}
    void set_baseband_bandwidth(uint32_t x){note('B');bw=x;}
    void set_modulation(Mode x){note('M');mode=x;}
    void set_rf_amp(bool x){note('A');amp=x;}
    void set_lna(uint8_t x){note('L');lg=x;}
    void set_vga(uint8_t x){note('V');vg=x;}
    void set_hidden_offset(int64_t x){note(x?'X':'H');}
    void enable(){note('E');enabled=true;}
    void disable(){note('D');enabled=false;}
};
int main(){
    unsigned pair_cases=0;
    for(uint32_t a:{0u,1u,9u,10u,99u,100u,9999u,10000u,UINT32_MAX})
        for(uint32_t b:{0u,1u,9u,10u,99u,100u,9999u,10000u,UINT32_MAX}){
            char actual[22],expected[24];
            neptun_indicator::local_format::unsigned_pair(actual,a,b);
            std::snprintf(expected,sizeof expected,"%u/%u",a,b);
            if(std::strcmp(actual,expected))return EXIT_FAILURE;
            ++pair_cases;
        }
    std::printf("A09_UNSIGNED_PAIR_HOST_PASS cases=%u\n",pair_cases);
    unsigned timing_cases=0;
    for(uint32_t total=0;total<=9999;++total){
        for(uint32_t audio:{0u,total/2,total}){
            char actual[10],expected[24];
            neptun_indicator::local_format::timing_pair(total,audio,actual);
            std::snprintf(expected,sizeof expected,"%u/%u",total,audio);
            if(std::strcmp(actual,expected))return EXIT_FAILURE;
            ++timing_cases;
        }
    }
    char invalid_timing[10];
    for(uint32_t total:{10000u,UINT32_MAX}){
        neptun_indicator::local_format::timing_pair(total,0,invalid_timing);
        if(std::strcmp(invalid_timing,"---"))return EXIT_FAILURE;
        ++timing_cases;
    }
    neptun_indicator::local_format::timing_pair(4,5,invalid_timing);
    if(std::strcmp(invalid_timing,"---"))return EXIT_FAILURE;
    std::printf("A09_TIMING_PAIR_HOST_PASS cases=%u\n",timing_cases+1);
    namespace rfctl=neptun_indicator::rf_lifecycle;
    RfMock rx;rfctl::Snapshot<RfMock::Mode> saved{};
    rfctl::save(rx,saved);
    if(rx.count||saved.center!=100000000||saved.rate!=10000000||saved.bandwidth!=8000000||
       saved.mode!=RfMock::Mode::Other||saved.gain.lna!=24||saved.gain.vga!=32||!saved.gain.amp)return EXIT_FAILURE;
    rfctl::start(rx,saved);
    if(std::strcmp(rx.trace,"MRBALVHE")||!rx.enabled||rx.bw!=12000000||
       !rfctl::matches(rx,100000000,20000000,{24,32,false}))return EXIT_FAILURE;
    rx.reset();
    if(!rfctl::retune(rx,105000000,5000000,{8,16,true})||std::strcmp(rx.trace,"RALVF")||
       !rfctl::matches(rx,105000000,5000000,{8,16,true}))return EXIT_FAILURE;
    rx.reset();
    if(!rfctl::retune(rx,105000000,5000000,{8,16,true})||rx.count)return EXIT_FAILURE;
    rx.ignore_center=true;
    if(rfctl::retune(rx,106000000,5000000,{8,16,true}))return EXIT_FAILURE;
    rx.ignore_center=false;rx.ignore_rate=true;
    if(rfctl::retune(rx,105000000,10000000,{8,16,true}))return EXIT_FAILURE;
    rx.ignore_rate=false;
    if(rfctl::matches(rx,105000000,5000000,{16,16,true})||
       rfctl::matches(rx,105000000,5000000,{8,18,true})||
       rfctl::matches(rx,105000000,5000000,{8,16,false}))return EXIT_FAILURE;
    rx.reset();rfctl::restore(rx,saved);
    if(std::strcmp(rx.trace,"DFMRBALV")||rx.enabled||rx.bw!=saved.bandwidth||
       rx.mode!=saved.mode||!rfctl::matches(rx,saved.center,saved.rate,saved.gain))return EXIT_FAILURE;
    std::puts("A08_RF_LIFECYCLE_HOST_PASS");

    namespace mr=neptun_indicator::menu_routes;
    // Verify the shared checkpoint algorithm with variable length and
    // empty labels; real RF strings have an independent compile-time
    // previous-offset oracle in rf_menu.hpp.
    char pool[512]{};uint16_t checkpoint[8]{},offset[64]{};
    unsigned used=0;
    for(unsigned i=0;i<64;++i){
        offset[i]=uint16_t(used);
        if(!(i&7u))checkpoint[i>>3]=uint16_t(used);
        for(unsigned j=0;j<i%7;++j)pool[used++]=char('A'+(i+j)%26);
        pool[used++]=0;
    }
    for(unsigned i=0;i<64;++i)if(mr::label_at(pool,checkpoint,i)!=pool+offset[i])return EXIT_FAILURE;
    if(mr::label_at(pool,checkpoint,64)!=pool+offset[35]||
       mr::label_at(pool,checkpoint,UINT32_MAX)!=pool+offset[35])return EXIT_FAILURE;
    std::puts("A09_RF_LABEL_CHECKPOINT_HOST_PASS cases=66");
    // Exhaustive descriptor permission and dependency oracle over both
    // domains, all native page/row routes and invalid indices.
    unsigned descriptor_checks=0;
    for(unsigned mode=0;mode<2;++mode)for(unsigned page=0;page<12;++page)
        for(unsigned row=0;row<8;++row){
            const auto d=mr::describe(mode!=0,page,row);
            const unsigned n=mr::field(d.code);
            if(d.code!=mr::route(mode!=0,page,row))return EXIT_FAILURE;
            if((d.kind==mr::Kind::Blank)!=(n==mr::blank))return EXIT_FAILURE;
            if(row<6&&n!=mr::blank){
                const bool general=mode&&page<2;
                for(unsigned count=0;count<=8;++count)for(unsigned index=0;index<=8;++index)
                    if(mr::available(general,d,row,index,count)!=(general||(page==7?row<count:index<count)))return EXIT_FAILURE;
                const unsigned expected=page==2&&n>=12&&n<=15?3u<<(row&~1u):1u<<row;
                if(mr::dirty_rows(d,row)!=expected||mr::dirty_rows(d.code,row)!=expected)return EXIT_FAILURE;
            }
            ++descriptor_checks;
        }
    namespace cal=neptun_indicator::scale_calibration;
    auto old_bound=[](int v,int d,int lo,int hi){
        if(d>hi-lo)d=hi-lo;
        if(d<lo-hi)d=lo-hi;
        const int x=v+d;return x<lo?lo:x>hi?hi:x;
    };
    unsigned scale_checks=0;
#if defined(NEPTUN_RF_CAL_ROLE)
    constexpr int ui_high_limit=3;
#else
    constexpr int ui_high_limit=30;
#endif
    for(int a=-1200;a<=20;a+=7)for(int span=10;span<=1230;span+=31)
        for(int delta:{INT_MIN,-100,-1,0,1,100,INT_MAX})for(unsigned upper=0;upper<2;++upper){
            neptun_indicator::Scale x{},y{};
            x.low=double(a)/10;x.step=double(span)/600;x.segments=60;y=x;
            const double high=cal::high(x),low=x.low;
            const bool expected=upper?cal::bounds(x,low,old_bound(int(std::round(high)),delta,-119,ui_high_limit)):
                                      cal::bounds(x,old_bound(int(std::round(low)),delta,-120,2),high);
            if(cal::edit_endpoint(y,upper!=0,delta)!=expected||x.low!=y.low||x.step!=y.step)return EXIT_FAILURE;
            int16_t v;
            if(!cal::display_db10(low,true,v)||v!=int16_t(std::round(10*low)))return EXIT_FAILURE;
            ++scale_checks;
        }
    for(int a=-1300;a<=50;++a)for(int delta:{INT_MIN,-100,-1,0,1,100,INT_MAX}){
        double v=double(a)/10;
        const double expected=5*old_bound(int(v/5),delta,-24,0);
        int16_t code;
        if(!cal::display_db10(v,false,code)||code!=int16_t(v*10)||
           !cal::edit_squelch(v,delta)||v!=expected)return EXIT_FAILURE;
        ++scale_checks;
    }
    double invalid=1e300;
    int16_t code;
    if(cal::edit_squelch(invalid,1)||cal::display_db10(invalid,true,code)||
       mr::bounded(INT_MAX,1,-120,2)!=2||mr::bounded(INT_MIN,-1,-120,2)!=-120)return EXIT_FAILURE;
    // Independent floating-point oracle, including every binary64 exponent
    // and sign plus adjacent representable values at both int32 boundaries.
    unsigned conversion_checks=0;uint64_t bits_seed=0x13579bdf12345678ULL;
    auto conversion_check=[&](double q){
        int out=0;
        const bool expected=std::isfinite(q)&&q>double(INT32_MIN)-1.0&&q<double(INT32_MAX)+1.0;
        const bool actual=cal::checked_trunc(q,out);
        ++conversion_checks;return actual==expected&&(!actual||out==int(q));
    };
    for(unsigned exponent=0;exponent<2048;++exponent)for(unsigned sign=0;sign<2;++sign)
        for(unsigned i=0;i<32;++i){
            bits_seed=bits_seed*6364136223846793005ULL+1;
            const uint64_t bits=(uint64_t(sign)<<63)|(uint64_t(exponent)<<52)|(bits_seed&0xfffffffffffffULL);
            double q;std::memcpy(&q,&bits,sizeof q);
            if(!conversion_check(q))return EXIT_FAILURE;
        }
    for(double q:{-2147483649.0,-2147483648.0,-0.0,0.0,2147483647.0,2147483648.0})
        if(!conversion_check(q)||!conversion_check(std::nextafter(q,-INFINITY))||
           !conversion_check(std::nextafter(q,INFINITY)))return EXIT_FAILURE;
    std::printf("A09_COMPACT_CONVERSION_HOST_PASS cases=%u\n",conversion_checks);
    std::printf("A09_DESCRIPTOR_AND_INTEGER_EDIT_HOST_PASS descriptors=%u scale=%u\n",descriptor_checks,scale_checks);
    // Independent old arithmetic oracle, including extreme encoder deltas.
    unsigned nav_checks=0;
    for(int count=1;count<=32;++count)for(int v=0;v<count;++v){
        for(int d:{INT32_MIN,-1000,-31,-1,0,1,31,1000,INT32_MAX}){
            int64_t expected=(int64_t(v)+d)%count;if(expected<0)expected+=count;
            if(mr::wrap(v,d,count)!=expected)return EXIT_FAILURE;
            ++nav_checks;
        }
        for(unsigned prev=0;prev<2;++prev){
            if(mr::channel_step(v,count,prev)!=(unsigned(v)+unsigned(count)+(prev?unsigned(count-1):1u))%unsigned(count))return EXIT_FAILURE;
            ++nav_checks;
        }
    }
    namespace bp=neptun_indicator::band_plan;
    // Exact old BAND FIT policy is independent of the compact threshold path.
    unsigned fit_checks=0;
    const auto verify_fit=[&](uint64_t width,bp::Config c){
        const auto effective=bp::effective(width,c);
        const auto expected=width>bp::max_width(c)?bp::Fit::Scan:
            width<bp::min_width(effective)?bp::Fit::Minimum:
            effective.rate!=c.rate?bp::Fit::AutoRate:bp::Fit::Ok;
        ++fit_checks;return bp::fit(width,c)==expected;
    };
    uint64_t fit_seed=123456789;
    for(unsigned rate=0;rate<3;++rate)for(unsigned dc=0;dc<3;++dc)for(unsigned avg=0;avg<4;++avg){
        const bp::Config c{uint8_t(rate),uint8_t(dc),uint8_t(avg)};
        for(uint64_t width=0;width<=100000;++width)if(!verify_fit(width,c))return EXIT_FAILURE;
        for(uint64_t center:{uint64_t(bp::max_width(c)),uint64_t(bp::min_width(c)),uint64_t(UINT32_MAX),uint64_t(7000000000ULL)})
            for(int d=-64;d<=64;++d)if(!verify_fit(center+d,c))return EXIT_FAILURE;
        for(unsigned i=0;i<65536;++i){
            fit_seed=fit_seed*6364136223846793005ULL+1;
            if(!verify_fit(fit_seed%7000000001ULL,c)||!verify_fit(fit_seed,c))return EXIT_FAILURE;
        }
        if(!verify_fit(UINT64_MAX,c))return EXIT_FAILURE;
    }
    std::printf("A09_BAND_FIT_EQUIVALENCE_PASS checks=%u\n",fit_checks);
    const auto compare_band=[](uint64_t lo,uint64_t hi,uint64_t cursor,bp::Config c){
        const uint64_t start=cursor?cursor:lo,left=hi-start;
        const uint32_t cap=bp::max_width(c);
        const uint64_t stop=left<=cap?hi:start+(left<2u*cap?(left+1u)/2u:cap);
        const auto slice=bp::slice(lo,hi,cursor,c);
        if(slice.start!=start||slice.stop!=stop)return false;
        const uint64_t width=stop-start,center=start+width/2;
        const auto offset=bp::sample_rate(c)/8;
        const int32_t bins=c.dc!=2||start>=stop||stop>bp::max_hz||!bp::valid(c)||width>cap?0:
            center>=offset?bp::offset_bins:-bp::offset_bins;
        const uint64_t tune=bins>0?center-offset:bins<0?center+offset:center;
        return bp::shift(start,stop,c)==bins&&bp::tune(start,stop,c)==tune;
    };
    unsigned band_checks=0;uint64_t seed=123456789;
    for(unsigned i=0;i<1048576;++i){
        seed=seed*6364136223846793005ULL+1;const uint64_t lo=seed%7000000001ULL;
        seed=seed*6364136223846793005ULL+1;uint64_t hi=lo+seed%40000001ULL;
        if(hi>bp::max_hz)hi=bp::max_hz;
        const bp::Config c{uint8_t(i%3),uint8_t((i/3)%3),uint8_t((i/9)%4)};
        if(!compare_band(lo,hi,0,c))return EXIT_FAILURE;
        if(!compare_band(lo,hi,lo+(hi-lo)/2,c))return EXIT_FAILURE;
        band_checks+=2;
    }
    for(unsigned rate=0;rate<3;++rate)for(unsigned dc=0;dc<4;++dc)for(unsigned avg=0;avg<5;++avg){
        const bp::Config c{uint8_t(rate),uint8_t(dc),uint8_t(avg)};
        const uint64_t off=bp::sample_rate(c)/8,cap=bp::max_width(c);
        const uint64_t starts[]={0,1,off-1,off,off+1,4294967295ULL,4294967296ULL,6999999999ULL,7000000000ULL};
        const uint64_t widths[]={0,1,2,cap-1,cap,cap+1,2*cap-1,2*cap,2*cap+1};
        for(auto lo:starts)for(auto width:widths){
            if(!compare_band(lo,lo+width,0,c))return EXIT_FAILURE;
            ++band_checks;
        }
    }
    std::printf("A09_SHARED_M0_ARITHMETIC_HOST_PASS band=%u navigation=%u\n",band_checks,nav_checks);
    namespace wl=neptun_indicator::widget_layout;
    const unsigned expected_footer[3][5]={{1,281,78,22,18},{81,281,78,22,20},{161,281,78,22,19}};
    const unsigned expected_menu[5][5]={{4,234,48,24,6},{56,234,48,24,7},{108,234,128,24,8},{4,270,112,28,9},{124,270,112,28,10}};
    for(unsigned group=0;group<2;++group){
        const auto* rows=group?wl::menu:wl::footer;
        const auto* expected=group?expected_menu:expected_footer;
        for(unsigned i=0;i<(group?5u:3u);++i){
            const auto& d=rows[i];const auto r=d.region();
            if(r.x!=expected[i][0]||r.y!=expected[i][1]||r.w!=expected[i][2]||r.h!=expected[i][3]||d.id!=expected[i][4])return EXIT_FAILURE;
        }
    }
    std::puts("A08_WIDGET_LAYOUT_HOST_PASS controls=8");
    // Independent HW02 route oracle for all reachable page/row pairs.
    const unsigned set_pages[]={0,1,3,9,5};
    const unsigned profile_pages[]={7,6,0,8,2};
    for(bool settings:{false,true}){
        const auto* pages=settings?set_pages:profile_pages;
        const unsigned count=5;
        for(unsigned j=0;j<count;++j){
            const unsigned page=pages[j];
            if(mr::next(settings,page)!=pages[(j+1)%count])return EXIT_FAILURE;
            const bool expected_nav=settings?(page!=0&&page!=1&&page!=5):page!=7;
            if(mr::channel_nav(settings,page)!=expected_nav)return EXIT_FAILURE;
            for(unsigned i=0;i<6;++i){
                unsigned n=6*page+i;bool edit=false;
                if(page==0){n=i;edit=true;}
                else if(settings&&page==1){n=i?41+i:10;edit=i<4;}
                // Retired duplicate diagnostic pages are not reachable.
                else if(page==9)n=57+i;
                else if(page==7){n=47+i;edit=true;}
                else if(page==6){n=36+i;edit=i!=0;}
                else if(!settings&&page==8){n=i==0?10:i==1?11:127;edit=i==0;}
                else if(page==2)edit=true;
                else if(page==5){n=i?127:30;edit=!i;}
                const auto code=mr::route(settings,page,i);
                if(mr::field(code)!=n||mr::editable(code)!=edit){
                    std::fprintf(stderr,"MENU_ROUTE_MISMATCH settings=%u page=%u row=%u expected=%u/%u actual=%u/%u\n",
                        unsigned(settings),page,i,n,unsigned(edit),mr::field(code),unsigned(mr::editable(code)));
                    return EXIT_FAILURE;
                }
            }
        }
    }
    if(mr::route(false,10,0)!=mr::blank||mr::route(true,0,6)!=mr::blank)return EXIT_FAILURE;
    std::puts("A08_MENU_ROUTE_HOST_PASS rows=60 page_transitions=10 channel_nav=10");
    for(unsigned page:{4u,8u})for(unsigned row=0;row<6;++row)
        if(mr::route(true,page,row)!=mr::blank||mr::next(true,page)!=0)return EXIT_FAILURE;
    const auto fit_route=mr::describe(false,8,1);
    if(mr::field(fit_route.code)!=11||mr::editable(fit_route.code)||
       fit_route.kind!=mr::Kind::Info||mr::dirty_rows(fit_route,1)!=2||
       mr::available(false,fit_route,1,0,0)||
       !mr::available(false,fit_route,1,0,1))return EXIT_FAILURE;
    std::puts("A09_DIAG_COMPACT_ROUTE_HOST_PASS");
    namespace cr=neptun_indicator::channel_readout;
    namespace sc=neptun_indicator::screen;
    namespace pv=neptun_indicator::presentation;
    cr::Record cache=cr::empty();
    if(cache.row.primary!=pv::unavailable||cache.quality()!=sc::c::Quality::Unconfigured)return EXIT_FAILURE;
    unsigned readout_cases=0;
    for(unsigned i=0;i<65536;++i){
        sc::ViewRecord v{};
        v.record.identity={1,2,3,uint64_t(i)+1,UINT64_MAX-100000+i};
        auto& r=v.record.row;
        r.primary=static_cast<int16_t>(int(i)-32768);
        r.secondary=static_cast<int16_t>(32767-int(i));
        r.absolute=r.primary;r.primary_count=i%61;r.secondary_count=(i/61)%61;r.flags=uint8_t(i&7);
        v.comparison=r.secondary;v.tone_hz=uint16_t(i);
        v.quality=static_cast<sc::c::Quality>((i/8)%9);
        v.primary_unit=(i&16)?sc::Unit::Dbfs:sc::Unit::RelativeDb;v.extra=uint8_t(i&63);
        cr::project(cache,v);
        const auto& c=cache.row;
        if(cache.end_us!=v.record.identity.end_us||c.primary!=r.primary||c.secondary!=r.secondary||
           c.absolute!=r.absolute||c.primary_count!=r.primary_count||c.secondary_count!=r.secondary_count||
           c.flags!=r.flags||cache.comparison!=v.comparison||cache.tone_hz!=v.tone_hz||
           cache.quality()!=v.quality||cache.primary_unit!=v.primary_unit||cache.extra!=v.extra)return EXIT_FAILURE;
        for(uint16_t rails:{uint16_t(0),uint16_t(1)}){
            for(int d:{-1,0,1000,1001}){
                const uint64_t now=d<0?cache.end_us-1:cache.end_us+unsigned(d);
                const bool expected=(v.quality==sc::c::Quality::Fresh||rails)&&
                    (now<v.record.identity.end_us||now-v.record.identity.end_us>1000);
                if(cr::expired(cache,rails,now,1000)!=expected)return EXIT_FAILURE;
                ++readout_cases;
            }
        }
    }
    cache=cr::empty();
    if(cache.row.primary!=pv::unavailable||cr::expired(cache,0,UINT64_MAX,1))return EXIT_FAILURE;
    std::printf("A08_CHANNEL_READOUT_HOST_PASS old=%zu new=%zu projection=65536 expiry=%u\n",sizeof(sc::ViewRecord),sizeof(cr::Record),readout_cases);
    for(int i=-32768;i<=32767;++i){
        char out[8];
        const auto code=static_cast<neptun_indicator::presentation::Db10>(i);
        neptun_indicator::local_format::decimal(code,out);
        auto reference=neptun_indicator::numeric::format(code);
        if(std::memcmp(out,reference.data,sizeof out))return EXIT_FAILURE;
    }
    namespace lf=neptun_indicator::local_format;
    for(uint32_t p=0;p<=32768;++p)
        if(lf::adc_db10_counts(p,false)!=int16_t(std::sqrt(double(p))*10.0+0.5))return EXIT_FAILURE;
    unsigned rms_cases=0;
    // Every integer transition of round(10*sqrt(p/2048)) is at
    // ceil((2*k+1)^2*128/25); check both sides plus the entire interval edge.
    for(uint32_t k=0;k<=1811;++k){
        const uint64_t q=uint64_t(2*k+1)*(2*k+1)*128u;
        const uint64_t threshold=(q+24u)/25u;
        for(int d=-2;d<=2;++d){
            const int64_t p=int64_t(threshold)+d;
            if(p<0||p>2048LL*32768)continue;
            const auto got=lf::adc_db10_counts(uint32_t(p),true);
            const uint64_t four_power=uint64_t(p)*25u;
            const uint64_t lower=got?uint64_t(2*got-1)*(2*got-1)*128u:0;
            const uint64_t upper=uint64_t(2*got+1)*(2*got+1)*128u;
            if(four_power<lower||four_power>=upper)return EXIT_FAILURE;
            ++rms_cases;
        }
    }
    if(lf::adc_db10_counts(0,true)!=0||lf::adc_db10_counts(2048u*32768u,true)!=1810||
       lf::adc_db10_counts(32769,false)!=neptun_indicator::presentation::unavailable)return EXIT_FAILURE;
    std::printf("A08_ADC_INTEGER_DISPLAY_PASS peak=32769 rms_boundaries=%u\n",rms_cases);
    using neptun_indicator::visual_peak::Pair;
    Pair a{},b{};
    a.avg.observe(60,1000);a.act.observe(20,1000);b.act.observe(10,1000);
    a.avg.observe(30,1200);
    if(a.packed(1500)!=(60|(20<<8))||a.avg.value(1549)!=60||
       a.avg.value(1550)!=59||a.avg.value(4500)!=0||b.act.value(1500)!=10)return EXIT_FAILURE;
    a.avg.observe(61,1500);
    if(a.avg.value(1550)!=59)return EXIT_FAILURE;
    a.avg.observe(60,1550);
    if(a.avg.value(2050)!=60)return EXIT_FAILURE;
    a.reset();if(a.packed(2050))return EXIT_FAILURE;
    a.avg.observe(5,UINT32_MAX-249u);
    if(a.avg.value(250u)!=5||a.avg.value(300u)!=4)return EXIT_FAILURE;
    unsigned flash_checks=0;
    for(unsigned n=0;n<=60;++n){
        for(uint32_t start:{0u,1000u,UINT32_MAX-10u}){
            Pair fast{};
            fast.flash.observe(n,start);fast.act.observe(n,start);
            for(unsigned age=0;age<=250;++age){
                const unsigned decay=age>25?(age-25)/3:0;
                const unsigned expected=decay>=n?0:n-decay;
                if(fast.flash.value(start+age)!=expected||
                   ((fast.display(start+age)>>16)&255u)!=expected||
                   uint16_t(fast.display(start+age))!=fast.packed(start+age))return EXIT_FAILURE;
                ++flash_checks;
            }
            fast.reset();if(fast.flash.value(start)||fast.packed(start))return EXIT_FAILURE;
        }
    }
    Pair flash{};
    flash.flash.observe(60,1000);flash.flash.observe(20,1010);flash.flash.observe(61,1011);
    if(flash.flash.at!=1000||flash.flash.value(1027)!=60||flash.flash.value(1028)!=59)return EXIT_FAILURE;
    std::printf("A09_VISUAL_FLASH_HOST_PASS cases=%u\n",flash_checks);
    namespace g=neptun_indicator::gain_step;
    unsigned cases=0;
    for(unsigned l=0;l<=40;l+=8)for(unsigned v=0;v<=62;v+=2){
        unsigned previous=0;
        const unsigned limit=(l+v+7)/8;
        for(unsigned a=0;a<=limit;++a){
            const auto applied=g::applied(l,v,a);
            const auto nominal=g::attenuation(l,v,a);
            if(applied.lna>l||applied.vga>v||applied.lna%8||applied.vga%2||
               l+v-applied.lna-applied.vga!=nominal||nominal<previous||
               g::adjust(l,v,a,true)!=(a<limit?a+1:a)||
               g::adjust(l,v,a,false)!=(a?a-1:0))return EXIT_FAILURE;
            previous=nominal;++cases;
        }
        if(previous!=l+v)return EXIT_FAILURE;
    }
    std::printf("A08_GAIN_STEP_HOST_PASS cases=%u\n",cases);
    namespace ar=neptun_indicator::auto_range;
    ar::State x{},y{};
    if(x.observe(40,62,true,true,1,32768)||x.step)return EXIT_FAILURE;
    x.mode(true);
    if(!x.observe(40,62,true,false,1,32768)||x.step!=1||y.step)return EXIT_FAILURE;
    if(!x.observe(40,62,true,true,0,8192)||x.step!=2)return EXIT_FAILURE;
    for(unsigned i=0;i<30;++i)if(x.observe(40,62,false,false,0,0))return EXIT_FAILURE;
    for(unsigned i=0;i<3;++i)if(x.observe(40,62,true,true,0,128))return EXIT_FAILURE;
    if(x.observe(40,62,true,true,0,129)||x.weak)return EXIT_FAILURE;
    for(unsigned i=0;i<3;++i)if(x.observe(40,62,true,true,0,128))return EXIT_FAILURE;
    if(!x.observe(40,62,true,true,0,128)||x.step!=1)return EXIT_FAILURE;
    for(unsigned i=0;i<30;++i)x.observe(40,62,true,false,1,32768);
    if(x.step!=13||x.observe(40,62,true,false,1,32768))return EXIT_FAILURE;
    x.mode(false);if(x.step||x.weak||x.automatic)return EXIT_FAILURE;
    std::puts("A08_AUTO_RANGE_HOST_PASS");
    namespace ic=neptun_indicator::input_calibration;
    const ic::Key key{99900000,100100000,5000000,200000,16,16,0,0};
    ic::Curve curve{key,{-600,-900},{-200,-500}};int16_t dbm=0;
    if(!ic::convert(curve,key,-400,true,false,dbm)||dbm!=-700)return EXIT_FAILURE;
    if(ic::convert(curve,key,-601,true,false,dbm)||ic::convert(curve,key,-199,true,false,dbm)||
       ic::convert(curve,key,-400,false,false,dbm)||ic::convert(curve,key,-400,true,true,dbm))return EXIT_FAILURE;
    auto other=key;other.vga=18;if(ic::convert(curve,other,-400,true,false,dbm))return EXIT_FAILURE;
    curve.high.dbm=-480;if(ic::valid(curve))return EXIT_FAILURE;
    namespace an=neptun_indicator::adaptive_noise;
    const int16_t left[8]={-900,-899,-901,-900,-500,-902,-898,-300};
    const int16_t right[8]={-903,-902,-901,-900,-899,-898,-897,-400};
    const int16_t occupied[8]={-500,-500,-500,-500,-500,-500,-500,-500};
    const auto floor=an::estimate(left,255,right,255,true);
    if(floor.status!=an::Status::Ready||floor.density<-903||floor.density>-897)return EXIT_FAILURE;
    int16_t delta=0;
    if(!an::excess(floor,-300,500,delta)||delta<97||delta>103)return EXIT_FAILURE;
    if(an::estimate(left,3,right,255,true).status!=an::Status::Insufficient||
       an::estimate(left,255,occupied,255,true).status!=an::Status::Disagreement||
       an::estimate(left,255,right,255,false).status!=an::Status::Invalid)return EXIT_FAILURE;
    for(unsigned mask=0;mask<256;++mask){
        int16_t value;
        unsigned n=0;for(unsigned i=0;i<8;++i)n+=(mask>>i)&1u;
        if(an::median(left,uint8_t(mask),value)!=(n>=3))return EXIT_FAILURE;
    }
    std::puts("A09_ADAPTIVE_NOISE_REFERENCE_HOST_PASS");
    namespace met=neptun_indicator::meter_render;
    met::Frame f{},previous{};
    unsigned pixel_checks=0;
    for(unsigned available=0;available<2;++available)
      for(unsigned count=0;count<=60;++count)
        for(unsigned peak=0;peak<=61;++peak){
            f.available=available;f.count[0]=f.count[1]=uint8_t(count);
            f.peaks=uint16_t(peak|(peak<<8));
            for(unsigned j=0;j<2;++j)for(unsigned k=0;k<60;++k){
                const bool marker=peak<=60&&k<peak&&peak-k<=2;
                const unsigned expected=marker?3:available?(k<count?2:1):0;
                if(met::pixel(f,j,k)!=expected)return EXIT_FAILURE;
                ++pixel_checks;
            }
        }
    f.available=true;f.rails=0;f.peaks=0;f.count[0]=10;f.count[1]=20;f.db[0]=-400;f.db[1]=-300;
    previous=f;
    if(!met::equal(f,previous))return EXIT_FAILURE;
    ++f.count[0];
    unsigned changed_pixels=0;
    for(unsigned k=0;k<60;++k)changed_pixels+=met::pixel(f,0,k)!=met::pixel(previous,0,k);
    if(changed_pixels!=1||met::text_changed(f,previous,0)||met::equal(f,previous))return EXIT_FAILURE;
    char padded[8];met::text(f,0,padded);
    if(std::strcmp(padded,"-40.0  "))return EXIT_FAILURE;
    f.db[0]=-1;met::text(f,0,padded);
    if(std::strcmp(padded,"-0.1   ")||!met::text_changed(f,previous,0))return EXIT_FAILURE;
    f.available=false;f.rails=2048;met::text(f,0,padded);
    if(std::strcmp(padded,"OVL    "))return EXIT_FAILURE;
    met::text(f,1,padded);if(std::strcmp(padded,"2048   "))return EXIT_FAILURE;
    std::printf("A09_METER_DELTA_HOST_PASS pixels=%u\n",pixel_checks);
    unsigned guard_pixels=0;
    for(unsigned g=1;g<=60;++g)for(unsigned a=0;a<2;++a){
        met::Frame marker{};marker.available=a;marker.count[0]=marker.count[1]=30;
        marker.guard=uint8_t(g);
        for(unsigned j=0;j<2;++j)for(unsigned k=0;k<60;++k){
 #if defined(NEPTUN_RF_CAL_ROLE)
            const unsigned expected=!j&&k+1==g?4:a?(k<30?2:1):0;
#else
            const unsigned expected=k+1==g?4:a?(k<30?2:1):0;
#endif
            if(met::pixel(marker,j,k)!=expected)return EXIT_FAILURE;
            ++guard_pixels;
        }
        auto no_marker=marker;no_marker.guard=0;
        if(met::equal(marker,no_marker))return EXIT_FAILURE;
    }
    std::printf("A09_GUARD_MARKER_HOST_PASS pixels=%u\n",guard_pixels);
    std::puts("A08_INPUT_CALIBRATION_REFERENCE_HOST_PASS");
    std::puts("A08_VISUAL_PEAK_HOST_PASS");
    std::puts("A08_LOCAL_FORMAT_HOST_PASS 65536");
}
