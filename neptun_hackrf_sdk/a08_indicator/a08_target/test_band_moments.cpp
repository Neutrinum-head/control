// SPDX-License-Identifier: GPL-2.0-or-later
#include "band_moments.hpp"
#include "fir_decimate2.hpp"
#include <cassert>
#include <cstdio>
namespace neptun_indicator::reference_band {
namespace bm=neptun_indicator::bounded;
constexpr unsigned n=2048;
constexpr uint32_t fs=20000000,nominal_width=10000000;
struct Section {
    float b{},a1{},a2{},i1{},i2{},q1{},q2{};
    void setup(float k,float damping){
        const float k2=k*k, norm=1/(1+damping*k+k2);
        b=k2*norm;a1=2*(k2-1)*norm;a2=(1-damping*k+k2)*norm;
        i1=i2=q1=q2=0;
    }
    inline float step(float x,float& z1,float& z2)const{
        const float t=b*x,y=t+z1;
        z1=2*t-a1*y+z2;z2=t-a2*y;return y;
    }
    void apply(float& i,float& q){i=step(i,i1,i2);q=step(q,q1,q2);}
};
struct Workspace {Section first,second;};
static_assert(sizeof(Workspace)==56,"bounded direct filter workspace");
inline unsigned warmup(uint64_t width,uint32_t rate){
    return width?unsigned((uint64_t(6)*rate+width-1)/width):n;
}
inline bool supported(uint64_t width){return band_plan::supported(width,{});}
// The validated prewarp argument is in [0,pi/4]. Restricted polynomial
// avoids general-purpose argument reduction and its large constant tables.
inline float prewarp(float x){
    const float z=x*x;
    const float sn=x*(1.0f+z*(-1.0f/6+z*(1.0f/120+z*(-1.0f/5040+z*(1.0f/362880-z/39916800)))));
    const float cs=1.0f+z*(-1.0f/2+z*(1.0f/24+z*(-1.0f/720+z*(1.0f/40320-z/3628800))));
    return sn/cs;
}
template<class Reader>
bool measure(Workspace& ws,Reader read,uint64_t width,bm::Block& out,int32_t center_bin=0,uint32_t* rail_count=nullptr,uint32_t rate=fs,rf_diag::Stats* diag=nullptr){
    if(rail_count)*rail_count=0;
    if((rate!=5000000&&rate!=10000000&&rate!=fs)||width<(rate+255)/256||width>rate/2||
       (center_bin!=0&&center_bin!=256&&center_bin!=-256)||(center_bin&&width>rate/5))return false;
    const unsigned skip=warmup(width,rate);
    if(skip>1536)return false;
    const float k=prewarp(1.57079632679f*float(width)/float(rate));
    ws.first.setup(k,1.847759065f);
    ws.second.setup(k,0.765366865f);
    uint32_t rails=0;
    bm::Block block{};
    for(unsigned pos=0;pos<n;++pos){
        const auto v=read(pos);
        if(v.i==-128||v.i==127||v.q==-128||v.q==127)++rails;
        if(diag){const uint32_t p=uint32_t(int(v.i)*v.i+int(v.q)*v.q);
            diag->sum_i+=v.i;diag->sum_q+=v.q;diag->sum_power+=p;
            if(p>diag->peak_power)diag->peak_power=p;}
        float i=v.i,q=v.q;
        if(center_bin){
            // Exact Fs/8 mixer, 8 phases; no oscillator drift or table.
            const unsigned phase=(center_bin>0?pos:0u-pos)&7u;
            if(phase&1){const float x=(i+q)*0.70710678118f;q=(q-i)*0.70710678118f;i=x;}
            if(phase&2){const float x=i;i=q;q=-x;}
            if(phase&4){i=-i;q=-q;}
        }
        ws.first.apply(i,q);ws.second.apply(i,q);
        if(pos<skip)continue;
        const float p=i*i+q*q;
        // A filter transient beyond the moment representation is invalid,
        // not an invented ADC rail. Continue raw diagnostics to block end.
        if(!std::isfinite(p)||p>bm::max_power){block.count=n;continue;}
        if(block.count>=n)continue;
        const uint32_t power=uint32_t(p+0.5f);
        const uint32_t env=bm::detail::envelope<bm::Path::FloatCorrected>(power);
        ++block.count;block.sum_power+=power;block.sum_q4+=env;
        block.sum_q4_squared+=uint64_t(env)*env;
        if(power>block.peak_power)block.peak_power=power;
    }
    if(rail_count)*rail_count=rails;
    if(diag){diag->rails=rails;diag->rate=rate;}
    if(rails||block.count!=n-skip||!bm::valid(block))return false;
    out=block;return true;
}
}

using namespace neptun_indicator;
namespace d=band_moments;
static double mean(const bounded::Block& b){return double(b.sum_power)/b.count;}
static void d16_response(){
    unsigned pulses=0;
    for(const uint32_t width:{1000000u,2000000u,5000000u,10000000u,12500000u,15000000u}){
        d::Workspace ws{};
        for(unsigned us:{4u,12u,32u})for(unsigned start:{176u,680u,1250u}){
            // Reproducible rectangular bursts inside one 20 MS/s observation.
            const auto input=[&](unsigned i){return IQ8{int8_t(i>=start&&i<start+20*us?60:0),0};};
            fractional_moments::Block out{};
            rf_diag::Stats diag{};
            assert(d::measure(ws,input,width,out,0,nullptr,20000000,&diag));
            assert(diag.rate==20000000&&diag.peak_power==3600&&diag.rails==0);
            assert(out.count==2048-d::warmup(width,20000000));
            assert(out.peak_power>uint32_t(3200u*65536u));
            const double energy=double(out.sum_power)/(65536.*3600.*20.*us);
            assert(energy>0.92&&energy<1.02);
            ++pulses;
        }
    }
    std::printf("D16_IN_BLOCK_BURSTS_PASS cases=%u\n",pulses);
}
int main(){
    d16_response();
    double worst=0;
    for(unsigned i=0;i<=65536;++i){
        const float x=0.7853981633974483f*float(i)/65536.0f;
        const double ref=std::tan(double(x));
        const double got=d::prewarp(x);
        assert(std::isfinite(got)&&got>=0);
        if(i)worst=std::max(worst,std::abs(got-ref)/ref);
        else assert(got==0);
    }
    assert(worst<5e-7);
    std::printf("A08_PREWARP_REFERENCE_PASS max_relative=%.9g\n",worst);
    d::Workspace ws{};bounded::Block b{};
    static_assert(sizeof(ws)==64,"bounded cached IIR workspace");
    const auto cw=[](unsigned){return IQ8{40,0};};
    const auto pulse=[](unsigned i){return IQ8{int8_t(i>=900&&i<1100?80:0),0};};
    for(uint8_t r=0;r<3;++r){
        band_plan::Config c{r,0,0};const auto rate=band_plan::sample_rate(c);
        const auto width=rate/100;
        uint32_t rails=0;
        rf_diag::Stats diag{};
        assert(d::measure(ws,cw,width,b,0,&rails,rate,&diag));
        assert(b.count==2048-d::warmup(width,rate)&&rails==0);
        assert(mean(b)>1590&&mean(b)<1610&&b.peak_power<1620);
        assert(diag.sum_i==81920&&diag.sum_q==0&&diag.sum_power==3276800);
        auto tone=[rate](unsigned i,uint32_t hz){
            const double phase=6.2831853071795864769*double(i)*hz/rate;
            return IQ8{int8_t(std::lround(60*std::cos(phase))),int8_t(std::lround(60*std::sin(phase)))};
        };
        assert(d::measure(ws,[&](unsigned i){return tone(i,width/2);},width,b,0,&rails,rate));
        assert(mean(b)>1700&&mean(b)<1900);
        assert(d::measure(ws,[&](unsigned i){return tone(i,width*2);},width,b,0,&rails,rate));
        assert(mean(b)<5);
        for(int sign=-1;sign<=1;sign+=2){
            const auto mixed=[sign](unsigned i){
                const double p=sign*6.2831853071795864769*(i%8)/8;
                return IQ8{int8_t(25+std::lround(30*std::cos(p))),int8_t(std::lround(30*std::sin(p)))};
            };
            assert(d::measure(ws,mixed,width,b,sign*256,&rails,rate));
            assert(mean(b)>870&&mean(b)<930);
            assert(d::measure(ws,[](unsigned){return IQ8{25,0};},width,b,sign*256,&rails,rate));
            assert(mean(b)<1);
        }
        assert(d::measure(ws,pulse,width,b,0,&rails,rate));
        assert(b.peak_power>4000&&mean(b)<2000);
        assert(!d::measure(ws,cw,rate/2048,b,0,&rails,rate));
        assert(!d::measure(ws,cw,rate,b,0,&rails,rate));
        assert(!d::measure(ws,[](unsigned i){return IQ8{int8_t(i==2?127:0),0};},width,b,0,&rails,rate)&&rails==1);
        std::printf("DIRECT_RATE_%u pulse_width_us=%.1f warmup=%u valid=%u\n",rate,200e6/rate,d::warmup(width,rate),2048-d::warmup(width,rate));
    }
    assert(band_plan::tune(99900000,100100000)==100000000);
    const band_plan::Config offset{0,2,0};
    assert(band_plan::tune(99900000,100100000,offset)==97500000);
    assert(band_plan::shift(99900000,100100000,offset)==256);
    assert(band_plan::tune(100000,300000,offset)==2700000);
    assert(band_plan::shift(100000,300000,offset)==-256);
    assert(!band_plan::supported(10000,{}));
    assert(!band_plan::supported(4000001,offset));
    assert(!band_plan::valid({3,0,0})&&!band_plan::valid({0,3,0})&&!band_plan::valid({0,0,4}));
    namespace bp=band_plan;
    for(uint8_t rate=0;rate<3;++rate){
        for(uint8_t dc=0;dc<3;++dc){
            const bp::Config c{rate,dc,0};
            const uint64_t lo=2400000000ULL,hi=2480000000ULL;
            uint64_t cursor=0,prior=lo;
            unsigned tiles=0;
            do{
                auto tile=bp::slice(lo,hi,cursor,c);
                assert(tile.start==prior&&tile.stop<=hi&&tile.stop>tile.start);
                assert(bp::supported(tile.stop-tile.start,c));
                prior=tile.stop;cursor=bp::advance(tile,hi);++tiles;
                assert(tiles<=80);
            }while(cursor);
            assert(prior==hi&&tiles==(80000000+bp::max_width(c)-1)/bp::max_width(c));
            const auto a=bp::slice(0,7000000000ULL,0,c);
            assert(a.start==0&&a.stop==bp::max_width(c));
            const auto b=bp::slice(0,7000000000ULL,7000000000ULL-bp::max_width(c),c);
            assert(b.stop==7000000000ULL&&bp::advance(b,7000000000ULL)==0);
            const uint64_t end=lo+bp::max_width(c)+1;
            auto t=bp::slice(lo,end,0,c);
            assert(bp::supported(t.stop-t.start,c));
            auto u=bp::slice(lo,end,bp::advance(t,end),c);
            assert(u.start==t.stop&&u.stop==end&&bp::supported(u.stop-u.start,c));
        }
    }
    // The shared actual rate policy preserves every old non-MANUAL/tiled
    // case; MANUAL whole-band selects the lowest full-covering rate.
#if !defined(NEPTUN_RF_CAL_ROLE)
    unsigned plans=0;
    auto compare_plan=[&](bp::Slice slice,bp::Config c,bool fast){
        const auto span=slice.stop-slice.start;
        const auto old=bp::effective_visit(span,c,fast);
        const auto plan=bp::plan_visit(slice,c,fast);
        assert(plan.rf.rate==old.rate&&plan.rf.dc==old.dc&&plan.rf.average==old.average);
        assert(plan.rate==bp::sample_rate(old)&&plan.width==bp::filter_width(span,old));
        assert(plan.center==bp::tune(slice.start,slice.stop,old));
        assert(plan.bins==bp::shift(slice.start,slice.stop,old));
        ++plans;
    };
#endif
    unsigned rate_checks=0;
    for(unsigned rate=0;rate<3;++rate)for(unsigned dc=0;dc<3;++dc)for(unsigned avg=0;avg<4;++avg){
        const bp::Config c{uint8_t(rate),uint8_t(dc),uint8_t(avg)};
        const uint32_t hz[]={20000000,10000000,5000000};
        auto check=[&](uint64_t width){
            unsigned old=rate;
            while(old<2&&width<(hz[old]+255)/256)++old;
            unsigned expected=old;
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(width>=(hz[old]+255)/256&&width<=hz[old]/(dc==2?5:2))
                for(unsigned k=old;k<3;++k)if(width<=hz[k]/(dc==2?5:2))expected=k;
#endif
            const auto a=bp::effective_visit(width,c,true),b=bp::effective_visit(width,c,false);
            assert(a.rate==expected&&b.rate==old&&a.dc==dc&&b.dc==dc&&a.average==avg&&b.average==avg);
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(width&&width<=bp::max_width(c)){
                compare_plan({0,width},c,true);
                compare_plan({bp::max_hz-width,bp::max_hz},c,true);
                compare_plan({4294967295ULL,4294967295ULL+width},c,true);
            }
#endif
            ++rate_checks;
        };
        for(uint64_t w=0;w<100000;++w)check(w);
        for(uint64_t edge:{1000000ULL,2000000ULL,2500000ULL,4000000ULL,5000000ULL,10000000ULL,4294967295ULL})
            for(int k=-128;k<=128;++k)check(edge+k);
        check(UINT64_MAX);
        uint64_t rng=1;for(unsigned k=0;k<10000;++k){rng=rng*6364136223846793005ULL+1;check(rng%12000000);}
#if !defined(NEPTUN_RF_CAL_ROLE)
        for(unsigned k=0;k<3;++k){
            const uint64_t cap=bp::max_width(c),end=bp::max_hz;
            const auto start=end-(k+1)*cap-1;
            uint64_t cursor=0;
            do{
                const auto slice=bp::slice(start,end,cursor,c);
                compare_plan(slice,c,false);
                cursor=bp::advance(slice,end);
            }while(cursor);
        }
        for(uint64_t mid:{624999ULL,625000ULL,625001ULL})
            compare_plan({mid-50,mid+51},c,true);
#endif
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    std::printf("A09_VISIT_PLAN_HOST_PASS plans=%u\n",plans);
#endif
    std::printf("A09_ADAPTIVE_RATE_HOST_PASS checks=%u\n",rate_checks);
    const auto narrow=bp::effective(1,{0,2,0});
    assert(narrow.rate==2&&bp::filter_width(1,narrow)==19532);
    assert(bp::supported(bp::filter_width(1,narrow),narrow));
    assert(bp::shift(2400000000ULL,2400000001ULL,narrow)==256);
    assert(bp::effective(50000,{0,0,0}).rate==1);
    // Exact differential regression against the pre-optimization loop.
    reference_band::Workspace old{};
    unsigned checks=0;
    for(uint8_t rr=0;rr<3;++rr){
        const uint32_t rate=bp::sample_rate({rr,0,0});
        for(uint32_t width:{(rate+255)/256,rate/100,rate/20,rate/5,rate/2}){
            for(int shift:{0,256,-256}){
                if(shift&&width>rate/5)continue;
                for(unsigned pass=0;pass<3;++pass){
                    auto read=[pass](unsigned j){
                        const uint32_t h=(j+pass*2048u)*1664525u+1013904223u;
                        return IQ8{int8_t(int((h>>17)&63)-32),int8_t(int((h>>23)&63)-32)};
                    };
                    bounded::Block a{},z{};rf_diag::Stats da{},dz{};
                    uint32_t ra=0,rz=0;
                    const bool ok=d::measure(ws,read,width,a,shift,&ra,rate,&da);
                    assert(ok==reference_band::measure(old,read,width,z,shift,&rz,rate,&dz));
                    assert(ra==rz&&da.sum_i==dz.sum_i&&da.sum_q==dz.sum_q&&
                           da.sum_power==dz.sum_power&&da.peak_power==dz.peak_power&&da.rate==dz.rate);
                    if(ok)assert(a.count==z.count&&a.sum_power==z.sum_power&&a.sum_q4==z.sum_q4&&
                        a.sum_q4_squared==z.sum_q4_squared&&a.peak_power==z.peak_power&&a.rail_count==z.rail_count);
                    ++checks;
                }
            }
        }
    }
    std::printf("A08_M4_EXACT_MOMENTS_PASS checks=%u\n",checks);
    namespace fir=fir_decimate2;
    uint32_t pair_rng=0xa091f123u;
    for(unsigned k=0;k<8192;++k){
        IQ8 v[31]{};
        for(auto& x:v){
            pair_rng=1664525u*pair_rng+1013904223u;
            x.i=int8_t(int((pair_rng>>16)&255u)-128);
            x.q=int8_t(int((pair_rng>>24)&255u)-128);
        }
        if(k==0)for(auto& x:v)x={-128,127};
        const auto reader=[&](unsigned j){return v[j];};
        const auto a=fir::output_scalar(reader,30),b=fir::output_paired(reader,30);
        assert(a.i==b.i&&a.q==b.q);
    }
    std::puts("A09_FIR_PAIRED_EXACT_HOST_PASS cases=8192");
    const auto dc=fir::output([](unsigned){return IQ8{37,-83};},30);
    assert(dc.i==37&&dc.q==-83);
    double ripple=0,stop=0;
    for(unsigned j=0;j<=10000;++j){
        auto response=[](double f){
            double a=16384;
            for(unsigned k=0;k<8;++k)a+=2*fir::side[k]*std::cos(6.283185307179586*f*(2*k+1));
            return a/32768;
        };
        ripple=std::max(ripple,std::abs(response(.17*j/10000)-1));
        stop=std::max(stop,std::abs(response(.33+.17*j/10000)));
    }
    assert(ripple<.004&&stop<.004);
    // Exact impulse coefficients and DC/Nyquist cancellation on actual kernel.
    const auto impulse=fir::output([](unsigned j){return IQ8{int8_t(j==15?64:0),0};},30);
    assert(impulse.i==32&&impulse.q==0);
    const auto nyquist=fir::output([](unsigned j){return IQ8{int8_t(j&1?60:-60),0};},30);
    assert(nyquist.i==0);
    std::printf("A08_FIR2_HOST_PASS ripple=%.8g stop=%.8g\n",ripple,stop);
    // Direct versus decimated finite observations. Raw diagnostics must
    // remain on the original sample clock, including discarded samples.
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        const uint32_t width=rate/100;
        bounded::Block a{},z{};rf_diag::Stats da{},dz{};
        uint32_t ra=0,rz=0;
        assert(d::can_decimate(width,rate,0)&&!d::can_decimate(width,rate,256));
        assert(!d::can_decimate(rate/16,rate,0));
        assert(d::measure(ws,cw,width,a,0,&ra,rate,&da,false));
        assert(d::measure(ws,cw,width,z,0,&rz,rate,&dz,true));
        assert(z.count==d::fir_count-d::warmup(width,rate/2));
        assert(mean(z)>1590&&mean(z)<1610);
        assert(da.sum_i==dz.sum_i&&da.sum_q==dz.sum_q&&da.sum_power==dz.sum_power&&
               da.peak_power==dz.peak_power&&dz.rate==rate&&ra==rz);
        auto tone=[rate](unsigned j,uint32_t f){
            const double p=6.283185307179586*double(j)*f/rate;
            return IQ8{int8_t(std::lround(90*std::cos(p))),int8_t(std::lround(90*std::sin(p)))};
        };
        auto edge=[&](unsigned j){return tone(j,width/2);};
        assert(d::measure(ws,edge,width,a,0,nullptr,rate,nullptr,false));
        assert(d::measure(ws,edge,width,z,0,nullptr,rate,nullptr,true));
        assert(std::abs(mean(z)/mean(a)-1)<.03);
        auto alias=[&](unsigned j){return tone(j,rate/2-width/4);};
        assert(d::measure(ws,alias,width,z,0,nullptr,rate,nullptr,true));
        assert(mean(z)<1);
        for(unsigned phase=0;phase<2;++phase){
            auto burst=[phase](unsigned j){return IQ8{int8_t(j>=900+phase&&j<1100+phase?80:0),0};};
            assert(d::measure(ws,burst,width,a,0,nullptr,rate,nullptr,false));
            assert(d::measure(ws,burst,width,z,0,nullptr,rate,nullptr,true));
            assert(z.peak_power>4000&&std::abs(double(z.peak_power)/a.peak_power-1)<.08);
        }
        auto clipped=[](unsigned j){return IQ8{int8_t(j==1?127:0),0};};
        assert(!d::measure(ws,clipped,width,z,0,&rz,rate,nullptr,true)&&rz==1);
        assert(!d::measure(ws,cw,width,z,256,nullptr,rate,nullptr,true));
    }
    // Raw peak survives all blocks in one averaging transaction; means/RMS
    // remain those of the last block, and a new transaction starts at zero.
    unsigned shared_peak_checks=0;
    for(unsigned blocks:{1u,2u,4u,8u})for(unsigned burst=0;burst<blocks;++burst){
        uint32_t maximum=0;
        for(unsigned k=0;k<blocks;++k){
            rf_diag::Stats last{};bounded::Block samples{};
            auto read=[&](unsigned i){return IQ8{int8_t(k==burst&&i==700?100:8),0};};
            assert(d::measure(ws,read,1000000,samples,0,nullptr,20000000,&last,false));
            const auto sum=last.sum_power;
            const auto mean_i=last.sum_i;
            rf_diag::retain_capture_peak(last,maximum);
            assert(last.peak_power==(k>=burst?10000u:64u));
            assert(last.sum_power==sum&&last.sum_i==mean_i&&rf_diag::valid(last));
            ++shared_peak_checks;
        }
        rf_diag::Stats next{};next.peak_power=64;maximum=0;
        rf_diag::retain_capture_peak(next,maximum);assert(next.peak_power==64);
    }
    std::printf("A09_SHARED_TRANSACTION_PEAK_HOST_PASS checks=%u\n",shared_peak_checks);
    // Six distinct channel geometries, repeated round-robin visits.
    // Compare the retained coefficients to a fresh workspace each time,
    // including geometry changes, clipping, and both rate paths.
    d::Workspace caches[6]{};
    unsigned cache_checks=0;
    for(unsigned pass=0;pass<16;++pass)for(unsigned j=0;j<6;++j){
        const uint32_t rate=20000000u>>(j%3);
        const uint32_t width=rate/(j<3?100u:10u)+(pass>=8?rate/1000u:0u);
        const int shift=j==5?256:0;
        const bool decimate=d::can_decimate(width,rate,shift);
        auto read=[=](unsigned i){
            const uint32_t h=(i+pass*2048u+j*131071u)*1664525u+1013904223u;
            return IQ8{int8_t(pass==7&&i==100?127:int((h>>17)&63)-32),
                       int8_t(int((h>>23)&63)-32)};
        };
        d::Workspace fresh{};
        bounded::Block a{},z{};rf_diag::Stats da{},dz{};
        uint32_t ra=0,rz=0;
        const bool ok=d::measure(caches[j],read,width,a,shift,&ra,rate,&da,decimate);
        assert(ok==d::measure(fresh,read,width,z,shift,&rz,rate,&dz,decimate));
        assert(ra==rz&&da.sum_i==dz.sum_i&&da.sum_q==dz.sum_q&&
               da.sum_power==dz.sum_power&&da.peak_power==dz.peak_power&&da.rate==dz.rate);
        assert(caches[j].width==fresh.width&&caches[j].rate==fresh.rate);
        if(ok)assert(a.count==z.count&&a.sum_power==z.sum_power&&a.sum_q4==z.sum_q4&&
            a.sum_q4_squared==z.sum_q4_squared&&a.peak_power==z.peak_power&&a.rail_count==z.rail_count);
        ++cache_checks;
    }
    std::printf("A09_ROUND_ROBIN_IIR_CACHE_HOST_PASS checks=%u\n",cache_checks);
    // A sparse one-count input has sub-ADC^2 filtered power. Compare
    // native fractional output with a floating oracle using the independent
    // reference filter, and ensure legacy quantization loses information.
    namespace fm=fractional_moments;
    unsigned fractional_checks=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        const uint32_t width=rate/100;
        for(unsigned spacing:{4u,8u,16u}){
            auto weak=[=](unsigned j){return IQ8{int8_t(j%spacing==0),0};};
            fm::Block f{};bounded::Block legacy{};
            assert(d::measure(ws,weak,width,f,0,nullptr,rate));
            assert(d::measure(ws,weak,width,legacy,0,nullptr,rate));
            assert(f.sum_power>0&&legacy.sum_power==0);
            reference_band::Workspace oracle{};
            const float k=reference_band::prewarp(1.57079632679f*float(width)/float(rate));
            oracle.first.setup(k,1.847759065f);oracle.second.setup(k,0.765366865f);
            double ps=0,es=0;
            for(unsigned j=0;j<2048;++j){
                float i=weak(j).i,q=0;
                oracle.first.apply(i,q);oracle.second.apply(i,q);
                if(j>=d::warmup(width,rate)){const double x=double(i)*i+double(q)*q;ps+=x;es+=std::sqrt(x);}
            }
            assert(std::abs(double(f.sum_power)/65536.0-ps)<=double(f.count)*0.00001);
            assert(std::abs(double(f.sum_envelope)/256.0-es)<=double(f.count)/512.0+0.001);
            fm::Block merged=f;
            for(unsigned j=1;j<8;++j)assert(fm::merge(merged,f,merged));
            assert(merged.count==8*f.count&&merged.sum_power==8*f.sum_power);
            uint64_t variance=0;assert(fm::variance_numerator(merged,variance));
            assert(d::measure(ws,weak,width,f,0,nullptr,rate,nullptr,true)&&f.sum_power>0);
            ++fractional_checks;
        }
    }
    fm::Block largest{uint64_t(fm::max_count)*fm::max_power,
        uint64_t(fm::max_count)*fm::max_env*fm::max_env,
        fm::max_count,fm::max_count*fm::max_env,0,fm::max_power};
    uint64_t variance=1;assert(fm::variance_numerator(largest,variance)&&variance==0);
    assert(!fm::merge(largest,largest,largest));
    std::printf("A09_FRACTIONAL_IQ_HOST_PASS checks=%u\n",fractional_checks);
    // Integrate the ACTUAL rounded coefficient response across the
    // original sample clock, including FIR alias bands. Independent
    // impulse-energy oracle includes both decimator input phases.
    unsigned enbw_checks=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        for(uint32_t width:{(rate+255)/256,rate/100,rate/32,rate/5,rate/2}){
            for(bool decimate:{false,true}){
                if(decimate&&!d::can_decimate(width,rate,0))continue;
                d::Workspace coeff{};
                bounded::Block dummy{};
                assert(d::measure(coeff,cw,width,dummy,0,nullptr,rate,nullptr,decimate));
                const double dc=d::digital_response_power(coeff,rate,decimate,0);
                assert(dc>0.95&&dc<1.05);
                constexpr unsigned points=16384;
                double response=0;
                for(unsigned j=0;j<points;++j){
                    const double f=(j+0.5)*double(rate)/(2*points);
                    response+=d::digital_response_power(coeff,rate,decimate,f);
                }
                const double enbw=rate*response/(points*dc);
                double energy=0;
                // For decimation, the two input polyphases together
                // account for all independent input samples.
                for(unsigned phase=0;phase<(decimate?2u:1u);++phase){
                    auto w=coeff;w.first.reset();w.second.reset();
                    for(unsigned j=0;j<8192;++j){
                        float i=0,q=0;
                        if(decimate){
                            const int lag=int(2*j+phase);
                            if(lag==15)i=0.5f;
                            else if(lag>=0&&lag<=30&&!(lag&1)){
                                const unsigned offset=unsigned(std::abs(lag-15));
                                i=float(fir_decimate2::side[(offset-1)/2])/32768.0f;
                            }
                        }else i=j==0?1.0f:0.0f;
                        w.first.apply(i,q);w.second.apply(i,q);
                        energy+=double(i)*i;
                    }
                }
                const double oracle=rate*energy/dc;
                assert(std::isfinite(enbw)&&enbw>0&&enbw<=rate);
                assert(std::abs(enbw/oracle-1)<0.015);
                std::printf("A09_DIGITAL_ENBW rate=%u width=%u decimate=%u hz=%.3f impulse=%.3f\n",
                    rate,width,unsigned(decimate),enbw,oracle);
                ++enbw_checks;
            }
        }
    }
    std::printf("A09_DIGITAL_ENBW_HOST_PASS checks=%u\n",enbw_checks);
    // Independent finite convolution row-energy reference in binary64.
    // It deliberately does NOT use the candidate autocorrelation recurrence.
    unsigned finite_checks=0;double worst_finite=0;
    d::NoiseBandwidthCache cache{};
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        for(uint32_t width:{(rate+255)/256,rate/100,rate/32,rate/5,rate/2}){
            for(bool decimate:{false,true}){
                if(decimate&&!d::can_decimate(width,rate,0))continue;
                d::Workspace coeff{};bounded::Block dummy{};
                assert(d::measure(coeff,cw,width,dummy,0,nullptr,rate,nullptr,decimate));
                const auto got=cache.get(coeff,rate,decimate);
                assert(got.effective_hz>0&&got.enbw_hz>0);
                const auto hit=cache.get(coeff,rate,decimate);
                assert(hit.effective_hz==got.effective_hz&&hit.enbw_hz==got.enbw_hz);
                const unsigned total=decimate?d::fir_count:d::n,skip=d::warmup(width,coeff.rate);
                double h[2*d::n+31]{},z1[2]{},z2[2]{},sum=0;
                const d::Section sections[2]={coeff.first,coeff.second};
                for(unsigned j=0;j<total;++j){
                    double x=j==0?1.0:0.0;
                    for(unsigned k=0;k<2;++k){
                        const auto& s=sections[k];const double t=double(s.b)*x;
                        x=t+z1[k];z1[k]=2*t-double(s.a1)*x+z2[k];z2[k]=t-double(s.a2)*x;
                    }
                    if(decimate){
                        h[2*j+15]+=x*0.5;
                        for(unsigned k=0;k<8;++k){
                            const unsigned m=2*k+1;
                            const double tap=double(fir_decimate2::side[k])/32768;
                            h[2*j+15-m]+=x*tap;h[2*j+15+m]+=x*tap;
                        }
                    }else h[j]+=x;
                    if(j>=skip){
                        double e=0;
                        for(unsigned k=0;k<=(decimate?2*j+30:j);++k)e+=h[k]*h[k];
                        sum+=e;
                    }
                }
                const double expected=rate*sum/(total-skip);
                const double dc=d::digital_response_power(coeff,rate,decimate,0);
                const double err=std::max(std::abs(got.effective_hz/expected-1),
                    std::abs(got.enbw_hz/(expected/dc)-1));
                worst_finite=std::max(worst_finite,err);
                assert(err<0.002);
                // Delay states do not participate in the cached geometry.
                coeff.first.i1=123;coeff.second.q2=-456;
                assert(cache.get(coeff,rate,decimate).effective_hz==got.effective_hz);
                ++finite_checks;
            }
        }
    }
    assert(!d::finite_noise_bandwidth({},20000000,false).effective_hz);
    std::printf("A09_FINITE_ENBW_CACHE_HOST_PASS checks=%u max_rel=%.9g\n",finite_checks,worst_finite);
    std::puts("A08_ADAPTIVE_DECIMATION_HOST_PASS");
    std::puts("A08_LOGICAL_BAND_SLICES_PASS");
    // Interleave six logical channels, retaining coefficients only.
    // Compare exact finite moments and ENBW against private workspaces.
    {
        d::Workspace per[6]{},shared{};
        d::PreparedCoefficients prepared[6]{};
        d::NoiseBandwidthCache old_cache[6]{},new_cache[6]{};
        unsigned checks=0,hits=0;
        for(unsigned k=0;k<72;++k){
            const unsigned j=k%6;
            const uint32_t rate=j<3?10000000u:20000000u;
            const uint32_t width=rate/(k<36?16u:8u);
            const bool decimate=(j%3)==2&&d::can_decimate(width,rate,0);
            const auto reader=[&](unsigned i){return IQ8{int8_t(int((i*17u+k)%81)-40),int8_t(int((i*29u+k)%81)-40)};};
            fractional_moments::Block a{},b{};
            prepared[j].restore(shared,width,decimate?rate/2:rate);
            assert(d::measure(per[j],reader,width,a,0,nullptr,rate,nullptr,decimate));
            assert(d::measure(shared,reader,width,b,0,nullptr,rate,nullptr,decimate));
            prepared[j].remember(shared);
            assert(a.count==b.count&&a.sum_power==b.sum_power&&a.sum_envelope==b.sum_envelope&&
                   a.sum_envelope_squared==b.sum_envelope_squared&&a.peak_power==b.peak_power&&a.rail_count==b.rail_count);
            const auto x=old_cache[j].get(per[j],rate,decimate);
            if(!new_cache[j].matches(shared,rate,decimate))
                for(unsigned n=0;n<6;++n)if(new_cache[n].matches(shared,rate,decimate)){new_cache[j]=new_cache[n];++hits;break;}
            const auto y=new_cache[j].get(shared,rate,decimate);
            assert(x.effective_hz==y.effective_hz&&x.enbw_hz==y.enbw_hz);
            ++checks;
        }
        assert(hits>0);
        std::printf("A09_SHARED_WORKSPACE_HOST_PASS cases=%u shared_cache_hits=%u\n",checks,hits);
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Use the actual fractional filter, not a second DSP implementation.
    // The optional audio tap may not change any measurement fields.
    unsigned pcm_checks=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u})
        for(bool decimate:{false,true})
            for(auto mode:{simple_demod::Mode::AM,simple_demod::Mode::FM}){
                const uint32_t width=rate/(decimate?64u:8u);
                d::Workspace plain{},audio{};
                simple_demod::Visit pcm;
                fractional_moments::Block x{},y{};
                const auto read=[](unsigned i){return IQ8{int8_t(int((i*17u)%81)-40),int8_t(int((i*29u)%81)-40)};};
                assert(d::measure(plain,read,width,x,0,nullptr,rate,nullptr,decimate));
                assert(d::measure(audio,read,width,y,0,nullptr,rate,nullptr,decimate,&pcm,mode));
                assert(x.count==y.count&&x.sum_power==y.sum_power&&x.sum_envelope==y.sum_envelope&&
                       x.sum_envelope_squared==y.sum_envelope_squared&&x.peak_power==y.peak_power&&x.rail_count==y.rail_count);
                assert(pcm.data()&&pcm.size()==uint64_t(y.count)*24000u/(decimate?rate/2:rate));
                const auto rail=[](unsigned i){return IQ8{int8_t(i==0?127:32),0};};
                assert(!d::measure(audio,rail,width,y,0,nullptr,rate,nullptr,decimate,&pcm,mode)&&!pcm.data());
                assert(d::measure(audio,read,width,y,0,nullptr,rate,nullptr,decimate,&pcm,simple_demod::Mode::Off)&&!pcm.data());
                assert(!d::measure(audio,read,0,y,0,nullptr,rate,nullptr,decimate,&pcm,mode)&&!pcm.data());
                ++pcm_checks;
            }
    std::printf("A09_PCM_SHARED_MOMENTS_HOST_PASS cases=%u\n",pcm_checks);
    // A single immutable IQ block contains two frequency-separated
    // signals: a CW and a burst. Each independent channel uses the
    // actual production filter, not cached moments from the other.
    unsigned shared_cases=0;
    double worst_mix=0,worst_magnitude=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        for(int k=-256;k<=256;++k){
            const int32_t hz=int32_t(int64_t(rate)*k/1024);
            d::SharedMixer m;m.setup(hz,rate);
            for(unsigned pos=0;pos<2048;++pos){
                float i=1,q=0;m.apply(i,q);
                const double a=6.2831853071795864769*double(pos)*hz/rate;
                worst_mix=std::max(worst_mix,std::hypot(double(i)-std::cos(a),double(q)+std::sin(a)));
                worst_magnitude=std::max(worst_magnitude,std::abs(std::hypot(double(i),double(q))-1));
                if((pos+1)%bounded::chunk_count==0)m.normalize();
            }
        }
        const uint32_t width=rate/32;
        const int32_t cw_hz=-int32_t(rate/10),burst_hz=int32_t(rate/12),empty_hz=int32_t(rate/5);
        IQ8 iq[2048];
        for(unsigned j=0;j<2048;++j){
            const double a=6.2831853071795864769*j*cw_hz/rate;
            const double b=6.2831853071795864769*j*burst_hz/rate;
            const double amp=j>=800&&j<1100?50:0;
            iq[j]={int8_t(std::lround(35*std::cos(a)+amp*std::cos(b))),
                   int8_t(std::lround(35*std::sin(a)+amp*std::sin(b)))};
        }
        const auto reader=[&](unsigned pos){return iq[pos];};
        d::Workspace wc{},wb{},we{};
        fractional_moments::Block cw{},burst{},empty{};
        rf_diag::Stats dc{},db{},de{};
        uint32_t rails=0;
        assert(d::measure(wc,reader,width,cw,0,&rails,rate,&dc,false,nullptr,simple_demod::Mode::Off,cw_hz)&&!rails);
        assert(d::measure(wb,reader,width,burst,0,&rails,rate,&db,false,nullptr,simple_demod::Mode::Off,burst_hz)&&!rails);
        assert(d::measure(we,reader,width,empty,0,&rails,rate,&de,false,nullptr,simple_demod::Mode::Off,empty_hz)&&!rails);
        assert(cw.count==burst.count&&burst.count==empty.count);
        const double pc=double(cw.sum_power)/cw.count/65536.0,pb=double(burst.sum_power)/burst.count/65536.0,pe=double(empty.sum_power)/empty.count/65536.0;
        assert(pc>1100&&pc<1350&&pb>250&&pb<600&&pe<3);
        assert(burst.peak_power>2000u*65536u&&cw.peak_power<1500u*65536u);
        assert(dc.sum_power==db.sum_power&&db.sum_power==de.sum_power&&dc.peak_power==db.peak_power&&db.peak_power==de.peak_power);
        // Reuse only raw diagnostics, not filtered moments.
        for(int32_t offset:{cw_hz,burst_hz,empty_hz}){
            d::Workspace ordinary{},cached{};
            fractional_moments::Block x{},y{};
            rf_diag::Stats a{},b{};
            uint32_t ra=0,rb=0;
            assert(d::measure(ordinary,reader,width,x,0,&ra,rate,&a,false,nullptr,simple_demod::Mode::Off,offset));
            assert(d::measure(cached,reader,width,y,0,&rb,rate,&b,false,nullptr,simple_demod::Mode::Off,offset,&dc));
            assert(x.sum_power==y.sum_power&&x.sum_envelope_squared==y.sum_envelope_squared&&
                x.count==y.count&&x.sum_envelope==y.sum_envelope&&x.rail_count==y.rail_count&&x.peak_power==y.peak_power);
            assert(ra==rb&&a.sum_i==b.sum_i&&a.sum_q==b.sum_q&&a.sum_power==b.sum_power&&
                a.peak_power==b.peak_power&&a.rails==b.rails&&a.rate==b.rate);
        }
        // Reject unsupported offsets, simultaneous exact+general shift,
        // and an unqualified pre-mixer decimation.
        assert(!d::measure(wb,reader,width,burst,0,nullptr,rate,nullptr,false,nullptr,simple_demod::Mode::Off,int32_t(rate/4)));
        assert(!d::measure(wb,reader,width,burst,256,nullptr,rate,nullptr,false,nullptr,simple_demod::Mode::Off,burst_hz));
        assert(!d::measure(wb,reader,width,burst,0,nullptr,rate,nullptr,true,nullptr,simple_demod::Mode::Off,burst_hz));
        ++shared_cases;
    }
    assert(worst_mix<0.002&&worst_magnitude<0.0001);
    std::printf("A09R_SHARED_IQ_HOST_PASS rates=%u oscillator_error=%.9g magnitude_error=%.9g\n",shared_cases,worst_mix,worst_magnitude);
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    for(uint8_t rate=0;rate<3;++rate)for(uint8_t dc=0;dc<3;++dc){
        const bp::Config cfg{rate,dc,0};
        const auto expected=rate==0&&dc!=2?15000000u:(dc==2?4000000u:10000000u)>>rate;
        assert(bp::max_width(cfg)==expected);
        assert(!bp::supported(uint64_t(expected)+1,cfg));
    }
    // Exact UI label equivalence to the previous effective_visit call.
    // Exercise every rate/DC/mode and all boundaries, including spans
    // beyond 32 bits. Only the display classifier changed.
    unsigned fit_cases=0;
    uint32_t random=0x1bec9ad3u;
    for(uint8_t rate=0;rate<3;++rate)for(uint8_t dc=0;dc<3;++dc)for(bool manual:{false,true}){
        const bp::Config cfg{rate,dc,0};
        auto compare=[&](uint64_t width){
            const auto fit=bp::fit(width,cfg);
            const bool old=fit==bp::Fit::AutoRate||
                (fit==bp::Fit::Ok&&bp::effective_visit(width,cfg,manual).rate!=cfg.rate);
            assert(bp::display_auto_rate(fit,width,cfg,manual)==old);
            ++fit_cases;
        };
        for(uint8_t r=0;r<3;++r){
            const bp::Config edge{r,dc,0};
            for(uint64_t v:{uint64_t(bp::min_width(edge)),uint64_t(bp::max_width(edge)),
                            uint64_t(bp::minimum_supported_width),uint64_t(0xffffffffu),bp::max_hz}){
                compare(v-1);compare(v);compare(v+1);
            }
        }
        compare(0);compare(UINT64_MAX);
        for(unsigned j=0;j<4096;++j){
            random=random*1664525u+1013904223u;
            compare(random%16000001u);
            compare(uint64_t(random)*2u);
        }
    }
    std::printf("BAND_FIT_DISPLAY_EQUIVALENCE_PASS cases=%u\n",fit_cases);
    unsigned wide_cases=0;
    for(uint32_t width:{10000001u,12500000u,15000000u}){
        for(double f:{0.0,0.25*width,0.5*width,8500000.0}){
            auto read=[f](unsigned j){
                const double x=6.283185307179586*f*j/20000000;
                return IQ8{int8_t(std::lround(32*std::cos(x))),int8_t(std::lround(32*std::sin(x)))};
            };
            d::Workspace wide{};fractional_moments::Block actual{};
            uint32_t rails=0;
            assert(d::measure(wide,read,width,actual,0,&rails,20000000));
            assert(!rails&&actual.count==d::n-d::warmup(width,20000000));
            const auto mean=double(actual.sum_power)/actual.count/65536.0;
            const auto response=d::digital_response_power(wide,20000000,false,f);
            assert(std::abs(mean-1024*response)<45);
            assert(!d::measure(wide,read,width,actual,256,&rails,20000000));
            assert(!d::measure(wide,read,width,actual,0,&rails,20000000,nullptr,false,nullptr,simple_demod::Mode::Off,1000));
            assert(!d::measure(wide,read,width,actual,0,&rails,20000000,nullptr,true));
            assert(!d::measure(wide,read,15000001,actual,0,&rails,20000000));
            assert(!d::measure(wide,read,width,actual,0,&rails,10000000));
            ++wide_cases;
        }
    }
    std::printf("SCAN15_SHARED_HOST_PASS wide=%u\n",wide_cases);
#endif
    std::puts("A08_BAND_MOMENTS_HOST_PASS");
}
