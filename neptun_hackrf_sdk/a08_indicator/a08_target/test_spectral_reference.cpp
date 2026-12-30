// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectral_reference.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
namespace sr=neptun_indicator::spectral_reference;
namespace ro=neptun_indicator::rf_observation;
namespace an=neptun_indicator::adaptive_noise;
static bool convert(float p,int16_t& out){
    if(!(p>0)||!std::isfinite(p))return false;
    const double db=100*std::log10(double(p));
    if(db<-2000||db>100)return false;
    out=int16_t(std::round(db));return true;
}
static void transform(neptun_dsp::Block& x){
    neptun_dsp::Block y{};
    for(unsigned k=0;k<256;++k)for(unsigned n=0;n<256;++n){
        const double a=-6.283185307179586*k*n/256.0;
        y[k]+=x[neptun_dsp::reverse8(n)]*neptun_dsp::Complex(float(std::cos(a)),float(std::sin(a)));
    }
    x=y;
}
// Preserve the original 64-bit implementation as an independent oracle.
static bool select_reference(uint32_t rate,uint32_t usable,int32_t channel_lo,int32_t channel_hi,sr::Selection& out){
    out={};
    if((rate!=5000000&&rate!=10000000&&rate!=20000000)||!usable||usable>rate||
       channel_lo>=channel_hi||int64_t(channel_lo)*2< -int64_t(usable)||int64_t(channel_hi)*2>usable)return false;
    const int64_t lo=int64_t(channel_lo)*256,hi=int64_t(channel_hi)*256;
    unsigned l=0,r=0;
    for(unsigned j=0;j<256;++j){
        // Start nearest the channel on each side, moving outward.
        const unsigned k=255-j;
        const int64_t x=(int64_t(k)-128)*rate;
        const int64_t y=(int64_t(j)-128)*rate;
        const int64_t guard=3*int64_t(rate);
        if(l<an::cells&&x<=lo-guard&&2*(x-rate)>=-int64_t(usable)*256&&
           2*(x+rate)<=int64_t(usable)*256&&(k<126||k>130)){
            out.left[l]=uint8_t(k);out.lm|=uint8_t(1u<<l++);
        }
        if(r<an::cells&&y>=hi+guard&&2*(y-rate)>=-int64_t(usable)*256&&
           2*(y+rate)<=int64_t(usable)*256&&(j<126||j>130)){
            out.right[r]=uint8_t(j);out.rm|=uint8_t(1u<<r++);
        }
    }
    return l>=3&&r>=3;
}
int main(){
    unsigned selection_checks=0;
    uint32_t seed=0x16ac2789u;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        for(unsigned j=0;j<16384;++j){
            seed=seed*1664525u+1013904223u;
            const uint32_t usable=1+seed%rate;
            seed=seed*1664525u+1013904223u;
            const int32_t lo=int32_t(seed%(usable+1))-int32_t(usable/2);
            seed=seed*1664525u+1013904223u;
            const int32_t hi=int32_t(seed%(usable+1))-int32_t(usable/2);
            sr::Selection old{},now{};
            assert(select_reference(rate,usable,lo,hi,old)==sr::select(rate,usable,lo,hi,now));
             assert(sr::enough_sides(rate,usable,lo,hi)==(now.lm>=7&&now.rm>=7));
            assert(old.lm==now.lm&&old.rm==now.rm);
            for(unsigned i=0;i<an::cells;++i)assert(old.left[i]==now.left[i]&&old.right[i]==now.right[i]);
            ++selection_checks;
        }
    }
    // Exhaust bin-edge/guard/DC decisions including odd usable
    // bandwidths. Compare complete selection, not just status.
    unsigned edge_checks=0;
    for(uint32_t rate:{5000000u,10000000u,20000000u}){
        for(int edge=-128;edge<=128;++edge){
            for(int delta:{-1,0,1}){
                const int32_t lo=int32_t(int64_t(edge)*rate/256)+delta;
                const int32_t hi=lo+int32_t(rate/128);
                for(uint32_t usable:{rate/4-1,rate/4,rate/2,rate-1,rate}){
                    sr::Selection old{},now{};
                    assert(select_reference(rate,usable,lo,hi,old)==sr::select(rate,usable,lo,hi,now));
             assert(sr::enough_sides(rate,usable,lo,hi)==(now.lm>=7&&now.rm>=7));
                    assert(old.lm==now.lm&&old.rm==now.rm);
                    for(unsigned i=0;i<an::cells;++i)assert(old.left[i]==now.left[i]&&old.right[i]==now.right[i]);
                    ++edge_checks;
                }
            }
        }
    }
    std::printf("A09_BIN_SELECTION_EXACT_HOST_PASS cases=%u edges=%u\n",selection_checks,edge_checks);
    sr::Selection s{};
    assert(sr::select(20000000,10000000,-1000000,1000000,s));
    assert(s.lm==255&&s.rm==255);
    for(unsigned i=0;i<8;++i){
        assert((int(s.left[i])-128)*20000000LL<=-1000000LL*256-60000000);
        assert((int(s.right[i])-128)*20000000LL>=1000000LL*256+60000000);
        if(i){assert(s.left[i]<s.left[i-1]);assert(s.right[i]>s.right[i-1]);}
    }
    neptun_dsp::Power p{};
    p.fill(1.5f*20000000/256*1e-10f);
    p[s.left[0]]*=1000;p[s.right[0]]*=1000;
    auto floor=sr::density(p,s,20000000,true,convert);
    assert(floor.status==an::Status::Ready&&floor.density==-1000);
    for(unsigned i=0;i<8;++i)p[s.right[i]]*=100;
    assert(sr::density(p,s,20000000,true,convert).status==an::Status::Disagreement);
    assert(sr::density(p,s,20000000,false,convert).status==an::Status::Invalid);
    assert(!sr::select(20000000,10000000,-4900000,4900000,s));
    assert(sr::select(20000000,10000000,-1000000,1000000,s));
    // Actual existing Hann transform on deterministic complex white noise.
    // One strong in-channel CW plus an adjacent isolated tone. The model
    // only checks density within statistical tolerance; not RF accuracy.
    neptun_dsp::Block work{};
    uint32_t rng=1234567;unsigned reads=0;
    auto sample=[&](unsigned n){
        ++reads;
        auto uniform=[&](){rng=1664525u*rng+1013904223u;return float(rng>>16)/65536.0f-0.5f;};
        const double a=6.283185307179586*16*n/256.0;
        return neptun_dsp::Complex(0.03f*uniform(),0.03f*uniform())+
            neptun_dsp::Complex(0.1f,0)+neptun_dsp::Complex(0.02f*float(std::cos(a)),0.02f*float(std::sin(a)));
    };
    const auto measured=sr::measure(work,p,s,20000000,true,sample,transform,convert);
    assert(reads==2048&&measured.status==an::Status::Ready);
    const double expected=100*std::log10(2*0.03*0.03/12/20000000);
    assert(std::abs(measured.density-expected)<35);
    // Compare every selected linear cell against the independent full
    // DFT, on identical deterministic IQ. Keep the original tests intact.
    sr::CompactScratch compact{};
    unsigned cell_checks=0;double worst=0;
    for(unsigned pass=0;pass<6;++pass){
        sr::Selection chosen{};
        const int offset=int(pass%3)*200000-200000;
        assert(sr::select(20000000,10000000,offset-500000,offset+500000,chosen));
        neptun_dsp::Complex samples[2048];
        rng=0x12345678u+pass;
        for(unsigned j=0;j<2048;++j){
            auto u=[&](){rng=1664525u*rng+1013904223u;return float(rng>>16)/65536.0f-0.5f;};
            const double phase=6.283185307179586*(7+pass)*j/256.0;
            samples[j]={0.15f*u()+0.04f*float(std::cos(phase)),0.15f*u()+0.04f*float(std::sin(phase))};
        }
        auto reader=[&](unsigned j){return samples[j];};
        neptun_dsp::Power ref_power{};
        const auto reference=sr::measure(work,ref_power,chosen,20000000,true,reader,transform,convert);
        unsigned count=0;
        const auto candidate=sr::compact_measure(compact,chosen,20000000,true,[&](unsigned j){++count;return reader(j);},sr::compact_convert);
        assert(count==2048&&candidate.status==reference.status);
        if(candidate.status==an::Status::Ready)assert(std::abs(candidate.density-reference.density)<=1);
        for(unsigned side=0;side<2;++side)for(unsigned j=0;j<an::cells;++j){
            const unsigned k=side?chosen.right[j]:chosen.left[j];
            const unsigned mask=side?chosen.rm:chosen.lm;
            if(!(mask&(1u<<j)))continue;
            const double err=std::abs(double(compact.power[side][j])/ref_power[k]-1);
            worst=std::max(worst,err);assert(err<0.001);++cell_checks;
        }
    }
    assert(sr::compact_measure(compact,s,20000000,false,sample,sr::compact_convert).status==an::Status::Invalid);
    std::printf("A09_COMPACT_SELECTED_FFT_HOST_PASS cells=%u max_rel=%.9g scratch=%zu\n",cell_checks,worst,sizeof compact);
    ro::Context ctx{100000000,20000000,2000000,1,633,16,16,0,0};
    ro::Observation a{ctx,1,1,0,true},b=a;
    ro::Calibration cal{ctx,-1000,true,true};
    assert(ro::matches(cal,a));
    int16_t delta=0;
    assert(ro::relative(a,b,floor,-267,delta)&&delta==100);
    b.sequence++;assert(!ro::relative(a,b,floor,-267,delta));
    b.context.lna=8;assert(!ro::matches(cal,b));
    ro::GainTransfer g{ctx,b.context,-80,true};
    assert(ro::apply(g,a,b,-347,delta)&&delta==-267);
    b.rails=1;assert(!ro::apply(g,a,b,-347,delta));
    b.rails=0;b.context.response_id=2;assert(!ro::apply(g,a,b,-347,delta));
    // A global calibration is staged across all requested contexts,
    // without using or overwriting any channel profile. Synthetic test
    // qualification is explicit; physical 50-ohm confirmation is separate.
    ro::Context plan[3]={ctx,ctx,ctx};
    plan[1].center+=10000000;plan[2].lna=8;
    ro::Calibration staged[3]{};
    ro::GlobalSession session;
    using R=ro::GlobalSession::Result;
    assert(!session.begin(plan,staged,3,7,false,30));
    assert(!session.begin(plan,staged,3,0,true,30));
    auto duplicate=plan[1];plan[1]=plan[0];
    assert(!session.begin(plan,staged,3,7,true,30));plan[1]=duplicate;
    assert(session.begin(plan,staged,3,7,true,30));
    unsigned n=99;
    assert(!session.complete_table(n)&&n==0&&session.next()!=plan&&ro::same(*session.next(),plan[0]));
    // A caller may reuse the input array after begin; the run retains
    // the original exact context, not a borrowed mutable plan.
    const auto first_context=plan[0];
    ++plan[0].center;
    assert(ro::same(*session.next(),first_context)&&!ro::same(*session.next(),plan[0]));
    plan[0]=first_context;
    ro::NoiseFrame frame{{plan[0],7,1,0,true},{an::Status::Ready,-1000},-267,false};
    assert(session.observe(frame)==R::Accepted&&session.samples()==1);
    assert(session.observe(frame)==R::Rejected&&session.samples()==1);
    ++frame.observation.sequence;frame.density.density=-900;
    assert(session.observe(frame)==R::Unstable&&session.samples()==0);
    ++frame.observation.sequence;frame.density.density=-1000;
    frame.observation.rails=1;assert(session.observe(frame)==R::Rejected);
    frame.observation.rails=0;
    ++frame.observation.sequence;frame.observation.epoch=8;
    assert(session.observe(frame)==R::Rejected);frame.observation.epoch=7;
    unsigned samples=0;
    for(unsigned k=0;k<3;++k){
        frame.observation.context=plan[k];
        for(unsigned i=0;i<ro::GlobalSession::required;++i){
            ++frame.observation.sequence;frame.density.density=int16_t(-1000-10*k+int(i%3)-1);
            const auto status=session.observe(frame);
            assert(status==(i+1<ro::GlobalSession::required?R::Accepted:k==2?R::Complete:R::ContextComplete));
            ++samples;
        }
        if(k<2)assert(!session.complete_table(n)&&n==0);
    }
    assert(session.ready()&&!session.active()&&session.complete_table(n)==staged&&n==3);
    assert(staged[0].density_db10==-1000&&staged[1].density_db10==-1010&&staged[2].density_db10==-1020);
    frame.observation.context=plan[0];frame.density={an::Status::Ready,-900};frame.total_db10=-267;
    const auto* saved=ro::find(staged,n,frame.observation);assert(saved==staged);
    auto result=ro::evaluate(frame,saved);
    assert(result.receiver_valid&&result.receiver_excess==100&&!result.environment_valid);
    frame.background_qualified=true;result=ro::evaluate(frame,saved);
    assert(result.receiver_valid&&result.environment_valid&&result.environmental_excess==0);
    frame.observation.context.response_id++;
    assert(!ro::find(staged,n,frame.observation)&&!ro::evaluate(frame,saved).receiver_valid);
    frame.observation.rails=1;result=ro::evaluate(frame,saved);
    assert(!result.receiver_valid&&!result.environment_valid);
    frame.observation.rails=0;frame.observation.fresh=false;
    assert(!ro::evaluate(frame,saved).environment_valid);
    session.cancel();assert(!session.complete_table(n)&&n==0);
    assert(!session.begin(&staged[0].context,staged,1,8,true,30));
    // Typed native plan records have additional fields after Context.
    // The complete source object span is checked for aliasing and the
    // staged immutable snapshot is identical to the legacy array path.
    struct TypedPoint {ro::Context context;uint64_t start;uint32_t usable;};
    TypedPoint points[3]={{plan[0],0,1},{plan[1],0,2},{plan[2],0,3}};
    assert(session.begin_from(points,staged,3,19,true,30));
    assert(ro::same(*session.next(),plan[0]));
    ++points[0].context.center;
    assert(ro::same(*session.next(),plan[0]));
    session.cancel();
    points[0].context=plan[0];points[1].context=plan[0];
    assert(!session.begin_from(points,staged,3,19,true,30));
    // Staging aliases the whole source span: reject before dereferencing.
    assert(!session.begin_from(points,reinterpret_cast<ro::Calibration*>(points),1,19,true,30));
    assert(session.begin(plan,staged,3,20,true,30));
    assert(!session.rebind(21,true));
    frame.observation={plan[0],20,1,0,true};frame.density={an::Status::Ready,-1000};
    for(unsigned i=0;i<ro::GlobalSession::required;++i){
        frame.observation.sequence=i+1;
        assert(session.observe(frame)==(i+1==ro::GlobalSession::required?R::ContextComplete:R::Accepted));
    }
    assert(!session.rebind(21,false)&&!session.rebind(20,true)&&session.rebind(21,true));
    assert(!session.rebind(22,true));
    frame.observation={plan[1],20,99,0,true};assert(session.observe(frame)==R::Rejected);
    frame.observation.epoch=21;frame.observation.sequence=1;assert(session.observe(frame)==R::Accepted);
    // Complete the snapshot again for the unchanged cancellation oracle.
    session.cancel();assert(session.begin(plan,staged,3,30,true,30));
    for(unsigned k=0;k<3;++k){
        frame.observation={plan[k],30,0,0,true};
        for(unsigned i=0;i<ro::GlobalSession::required;++i){
            frame.observation.sequence=k*ro::GlobalSession::required+i+1;
            session.observe(frame);
        }
    }
    assert(session.ready());session.cancel();
    std::puts("A09_CAL_PHYSICAL_EPOCH_REBIND_HOST_PASS");
    // A cancelled new run never mutates a separately committed table.
    ro::Calibration committed[3]={staged[0],staged[1],staged[2]};
    assert(session.begin(plan,staged,3,9,true,30));
    session.cancel();assert(committed[0].complete&&!staged[0].complete);
    std::printf("A09_GLOBAL_CAL_SHARED_NOISE_HOST_PASS samples=%u contexts=3\n",samples);
    // Independent libm reference; do not substitute the candidate into
    // the original transform test until the result is checked.
    unsigned cases=0,logs=0;
    double max_db10=0,max_relative=0;
    auto compare=[&](float x){
        int16_t a=12345,b=12345;
        const bool ref=convert(x,a),got=sr::convert_power(x,b);
        assert(ref==got&&(!ref||a==b));
        int16_t native=12345,old=12345;
        const bool n=sr::compact_convert(x,native),o=sr::compact_convert_reference(x,old);
        assert(n==o&&(!o||native==old));
        float approx;
        if(neptun_indicator::compact_math::fp32::power_db10(x,approx)){
            const double error=std::abs(double(approx)-100*std::log10(double(x)));
            max_db10=std::max(max_db10,error);
            // Across the entire normal binary32 domain, not only RF range.
            assert(error<0.002);++logs;
        }
        ++cases;
    };
    for(int k=-2001;k<=101;++k){
        for(double boundary:{double(k),double(k)+0.5}){
            const float center=float(std::pow(10.0,boundary/100));
            float lo=center,hi=center;
            compare(center);
            for(unsigned i=0;i<32;++i){
                lo=std::nextafter(lo,0.0f);
                hi=std::nextafter(hi,std::numeric_limits<float>::infinity());
                compare(lo);compare(hi);
            }
        }
    }
    uint32_t random=0x12345678u;
    for(unsigned i=0;i<262144;++i){
        random^=random<<13;random^=random>>17;random^=random<<5;
        compare(neptun_indicator::compact_math::fp32::number(random));
    }
    for(float x:{0.0f,-0.0f,1.0f,10.0f,std::numeric_limits<float>::denorm_min(),
                 std::numeric_limits<float>::min(),std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})compare(x);
    for(unsigned i=0;i<=131072;++i){
        const float x=-16.0f*float(i)/131072;
        float y;
        assert(neptun_indicator::compact_math::fp32::release_exp(x,y));
        const double reference=std::exp(double(x));
        const double relative=std::abs(double(y)/reference-1.0);
        max_relative=std::max(max_relative,relative);
        assert(relative<2e-6);
    }
    float ignored;
    assert(!neptun_indicator::compact_math::fp32::release_exp(-17,ignored));
    assert(!neptun_indicator::compact_math::fp32::release_exp(1,ignored));
    assert(!neptun_indicator::compact_math::fp32::release_exp(std::numeric_limits<float>::quiet_NaN(),ignored));
    auto candidate=sr::density(p,s,20000000,true,sr::convert_power);
    auto reference=sr::density(p,s,20000000,true,convert);
    assert(candidate.status==reference.status&&candidate.density==reference.density);
    std::printf("A09_FP32_SPECTRAL_LOG_EXP_HOST_PASS cells=%u log=%u max_db10=%.9g exp=131073 max_relative=%.9g\n",cases,logs,max_db10,max_relative);
    std::printf("A09_SHARED_RF_REFERENCE_HOST_PASS reads=%u density=%d expected=%.1f\n",reads,measured.density,expected);
#if defined(NEPTUN_A09_LINEAR_ACT)
    // Every representable transition in the diagnostic range; compare
    // actual selected compact math as well as independent libm.
    sr::SpectralThresholds table{},repeat{};
    table.prepare();repeat.prepare();
    unsigned checks=0;
    auto exact_check=[&](uint32_t u){
        const float value=neptun_indicator::compact_math::fp32::number(u);
        int16_t a=12345,b=12345,c=12345,d=12345;
        const bool ref=sr::compact_convert_reference(value,a);
        assert(sr::compact_convert(value,b)==ref&&a==b);
        assert(table.convert(value,c)==ref&&a==c);
        assert(convert(value,d)==ref&&a==d);
        ++checks;
    };
    for(unsigned i=0;i<table.count;++i){
        assert(table.edge[i]==repeat.edge[i]&&(!i||table.edge[i]>table.edge[i-1]));
#if defined(NEPTUN_A09_SPECTRAL_Q31)
        assert(neptun_indicator::simple_spectral_q31::edge(i)==table.edge[i]);
#endif
        for(int delta=-32;delta<=32;++delta)exact_check(table.edge[i]+delta);
        int16_t a=0,b=0;
        assert(table.convert(neptun_indicator::compact_math::fp32::number(table.edge[i]-1),a)&&
               table.convert(neptun_indicator::compact_math::fp32::number(table.edge[i]),b));
        assert(a==int(i)-2000&&b==a+1);
    }
    for(uint32_t edge:{0x1e3ce509u,0x41200000u})for(int delta=-32;delta<=32;++delta)exact_check(edge+delta);
    uint32_t bits=0x12345678u;
    for(unsigned i=0;i<4000000;++i){bits^=bits<<13;bits^=bits>>17;bits^=bits<<5;exact_check(bits);}
    std::printf("A09_SPECTRAL_EXACT_THRESHOLDS_HOST_PASS checks=%u transitions=%u RAM=%zu\n",checks,table.count,sizeof table);
#if defined(NEPTUN_A09_SPECTRAL_Q31)
    // Complete positive admitted binary32 domain, compare against all
    // exact independently reconstructed transitions; no expensive log
    // in the exhaustive loop. Prior libm/compact tests above remain.
    unsigned j=0;uint64_t total=0;
    for(uint32_t u=0x1e3ce509u;;++u){
        while(j<table.count&&u>=table.edge[j])++j;
        int16_t out=12345;
        assert(sr::compact_convert(neptun_indicator::compact_math::fp32::number(u),out)&&out==int(j)-2000);
        ++total;if(u==0x41200000u)break;
    }
    std::printf("A09_Q31_SPECTRAL_EXHAUSTIVE_HOST_PASS cases=%llu\n",static_cast<unsigned long long>(total));
#endif
#endif
}
