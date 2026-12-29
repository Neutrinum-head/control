// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Direct complex channel selection; finite independent DMA blocks.
// Two Butterworth biquads, nominal -3 dB at half the requested width.
// No FFT, IFFT, circular convolution or filter state carried across gaps.
#include "../a08_3/block_moments.hpp"
#include "band_plan.hpp"
#include "rf_diag.hpp"
#include "fir_decimate2.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "simple_demod.hpp"
#endif
#if defined(NEPTUN_A09_NATIVE_ENV_SQRT)
#include "compact_math.hpp"
#endif
#include <type_traits>
#include <array>
// Filtered observations are not integer ADC samples. Q16 power and
// Q8 envelope preserve fractional information on the native finite path.
// Eight 2048-sample captures are the largest current averaging transaction.
namespace neptun_indicator::fractional_moments {
constexpr uint32_t max_count=8u*2048u,max_power=1u<<31,max_env=46341;
static_assert(uint64_t(max_count)*max_count*max_env*max_env<=UINT64_MAX,"variance bound");
static_assert(uint64_t(max_count)*max_env<=UINT32_MAX,"envelope bound");
struct Block {
    uint64_t sum_power{},sum_envelope_squared{};
    uint32_t count{},sum_envelope{},rail_count{},peak_power{};
};
inline bool valid(const Block& b){
    return b.count&&b.count<=max_count&&b.rail_count<=b.count&&
        b.peak_power<=max_power&&b.peak_power<=b.sum_power&&
        b.sum_power<=uint64_t(b.count)*b.peak_power&&
        b.sum_envelope<=b.count*max_env&&
        b.sum_envelope_squared<=uint64_t(b.sum_envelope)*max_env&&
        uint64_t(b.count)*b.sum_envelope_squared>=uint64_t(b.sum_envelope)*b.sum_envelope;
}
inline bool variance_numerator(const Block& b,uint64_t& out){
    if(!valid(b))return false;
    out=uint64_t(b.count)*b.sum_envelope_squared-uint64_t(b.sum_envelope)*b.sum_envelope;
    return true;
}
inline bool merge(const Block& a,const Block& b,Block& out){
    if(!valid(a)||!valid(b)||a.count>max_count-b.count)return false;
    Block m{a.sum_power+b.sum_power,a.sum_envelope_squared+b.sum_envelope_squared,
        a.count+b.count,a.sum_envelope+b.sum_envelope,a.rail_count+b.rail_count,
        std::max(a.peak_power,b.peak_power)};
    if(!valid(m))return false;
    out=m;return true;
}
}
namespace neptun_indicator::band_moments {
namespace bm=neptun_indicator::bounded;
constexpr unsigned n=2048;
constexpr uint32_t fs=20000000,nominal_width=10000000;
constexpr unsigned fir_first=fir_decimate2::taps-1;
constexpr unsigned fir_count=(n-1-fir_first)/2+1;
inline bool can_decimate(uint64_t width,uint32_t rate,int32_t shift){
    return shift==0&&width>0&&width<=rate/32;
}
struct Section {
    float b{},a1{},a2{},i1{},i2{},q1{},q2{};
    // Both cascaded sections use one implementation with distinct damping.
#if defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    void setup(float k,float k2,float damping){
        const float norm=1/(1+damping*k+k2);
        b=k2*norm;a1=2*(k2-1)*norm;a2=(1-damping*k+k2)*norm;
        reset();
    }
    void reset(){i1=i2=q1=q2=0;}
#if defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((always_inline))
#endif
    inline float step(float x,float& z1,float& z2)const{
        const float t=b*x,y=t+z1;
        z1=2*t-a1*y+z2;z2=t-a2*y;return y;
    }
#if defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((always_inline))
#endif
    inline void apply(float& i,float& q){i=step(i,i1,i2);q=step(q,q1,q2);}
};
struct Workspace {Section first,second;uint32_t width{},rate{};};
static_assert(sizeof(Workspace)==64,"bounded cached direct filter workspace");
// The delay states are reset for EVERY finite block. Only the six
// coefficient words and their exact geometry key need survive a switch.
struct PreparedCoefficients {
    uint32_t width{},rate{};
    float first_b{},first_a1{},first_a2{},second_b{},second_a1{},second_a2{};
    void restore(Workspace& w,uint32_t wanted_width,uint32_t wanted_rate)const{
        if(w.width==wanted_width&&w.rate==wanted_rate)return;
        if(!width||width!=wanted_width||rate!=wanted_rate)return;
        w.first.b=first_b;w.first.a1=first_a1;w.first.a2=first_a2;
        w.second.b=second_b;w.second.a1=second_a1;w.second.a2=second_a2;
        w.width=width;w.rate=rate;
    }
    void remember(const Workspace& w){
        if(width==w.width&&rate==w.rate)return;
        width=w.width;rate=w.rate;
        first_b=w.first.b;first_a1=w.first.a1;first_a2=w.first.a2;
        second_b=w.second.b;second_a1=w.second.a1;second_a2=w.second.a2;
    }
};
static_assert(sizeof(PreparedCoefficients)==32,"per-channel coefficient cache");
inline unsigned warmup(uint64_t width,uint32_t rate){
    return width?unsigned((uint64_t(6)*rate+width-1)/width):n;
}
// Both native filter and noise integral have already validated width
// and the supported sample rates. Their largest numerator is < 2^27.
// Keep the unrestricted host helper as a separate reference.
inline unsigned warmup_validated(uint32_t width,uint32_t rate){
    return (6u*rate+width-1u)/width;
}
inline bool supported(uint64_t width){return band_plan::supported(width,{});}
// The centered full-rate visit extends the prewarp domain to 3*pi/8. Restricted polynomial
// avoids general-purpose argument reduction and its large constant tables.
inline float prewarp(float x){
    const float z=x*x;
    const float sn=x*(1.0f+z*(-1.0f/6+z*(1.0f/120+z*(-1.0f/5040+z*(1.0f/362880-z/39916800)))));
    const float cs=1.0f+z*(-1.0f/2+z*(1.0f/24+z*(-1.0f/720+z*(1.0f/40320-z/3628800))));
    return sn/cs;
}
// Digital response evaluated from the actual rounded Section coefficients.
// c=cos(omega). Squared denominator uses the real and imaginary parts
// after multiplication by exp(j*omega); no complex temporaries.
inline double section_power(const Section& s,double c){
    const double a=double(s.a1)+(1.0+double(s.a2))*c;
    const double z=1.0-double(s.a2);
    const double numerator=2.0*double(s.b)*(1.0+c);
    return numerator*numerator/(a*a+z*z*(1.0-c*c));
}
inline double digital_response_power(const Workspace& ws,uint32_t input_rate,bool decimate,double f){
    const double w=6.2831853071795864769*f/input_rate;
    double fir=1;
    if(decimate){
        fir=16384;
        for(unsigned k=0;k<8;++k)fir+=2.0*fir_decimate2::side[k]*std::cos(w*(2*k+1));
        fir/=32768;
    }
    const double c=std::cos(decimate?2*w:w);
    return fir*fir*section_power(ws.first,c)*section_power(ws.second,c);
}
// Exact FIR autocorrelation at the output clock. Compute from the same
// Q15 coefficients used by output(); no independent response table.
constexpr int32_t fir_tap(unsigned i){
    return i==15?16384:(i&1u)?0:fir_decimate2::side[(i<15?14-i:i-16)/2];
}
constexpr std::array<float,16> noise_correlation(){
    std::array<float,16> out{};
    for(unsigned m=0;m<16;++m){
        int64_t sum=0;
        for(unsigned i=0;i+2*m<31;++i)sum+=int64_t(fir_tap(i))*fir_tap(i+2*m);
        out[m]=float(sum)*0x1p-30f;
    }
    return out;
}
inline constexpr auto fir_noise_correlation=noise_correlation();
struct NoiseBandwidth {float effective_hz{},enbw_hz{};};
// Finite-block white-input energy. For IIR impulse h[j], adding the
// next shifted FIR impulse increases cumulative row energy by
// h[j]^2 R[0] + 2*h[j]*sum_{m=1..15} h[j-m] R[m].
// R is the FIR autocorrelation at the output clock; direct path R=delta.
// Average ONLY the retained rows, including the actual zero-state start.
// effective_hz is for uncorrected total power. enbw_hz divides by the
// actual steady-state DC power gain. Neither is analog RF qualification.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline NoiseBandwidth finite_noise_bandwidth(const Workspace& ws,uint32_t input_rate,bool decimate){
    if(!ws.width||(input_rate!=5000000&&input_rate!=10000000&&input_rate!=fs)||
       ws.rate!=(decimate?input_rate/2:input_rate)||ws.width<(input_rate+255)/256||
       ws.width>input_rate/2||(decimate&&!can_decimate(ws.width,input_rate,0)))return {};
    const unsigned total=decimate?fir_count:n,skip=warmup_validated(ws.width,ws.rate);
    if(skip>=total)return {};
    auto a=ws.first,b=ws.second;a.reset();b.reset();
    float past[16]{},energy=0,sum=0;
    for(unsigned j=0;j<total;++j){
        float x=a.step(j==0?1.0f:0.0f,a.i1,a.i2);
        x=b.step(x,b.i1,b.i2);
        float cross=0;
        if(decimate){
            for(unsigned m=1;m<16;++m)cross+=past[(j-m)&15u]*fir_noise_correlation[m];
            energy+=x*(x*fir_noise_correlation[0]+2*cross);
            past[j&15u]=x;
        }else energy+=x*x;
        if(j>=skip)sum+=energy;
    }
    const float ga=(4*a.b)/((a.a1+1)+a.a2),gb=(4*b.b)/((b.a1+1)+b.a2);
    const float g=ga*gb,dc=g*g;
    const float effective=float(input_rate)*sum/float(total-skip);
    const float enbw=effective/dc;
    if(!(effective>0&&effective<=2.0f*input_rate&&enbw>0&&enbw<=1.001f*input_rate))return {};
    return {effective,enbw};
}
struct NoiseBandwidthCache {
    uint32_t width{},rate_key{};
    NoiseBandwidth value{};
    bool matches(const Workspace& ws,uint32_t rate,bool decimate)const{
        return width&&width==ws.width&&rate_key==(rate|(decimate?0x80000000u:0u));
    }
    NoiseBandwidth get(const Workspace& ws,uint32_t rate,bool decimate){
        const uint32_t key=rate|(decimate?0x80000000u:0u);
        if(width!=ws.width||rate_key!=key){
            value=finite_noise_bandwidth(ws,rate,decimate);
            width=ws.width;rate_key=key;
        }
        return value;
    }
};
#if !defined(NEPTUN_RF_CAL_ROLE)
// Bounded complex oscillator for a translated channel of a shared IQ
// block. Setup once per block, no trigonometric calls or divisions in
// the sample loop. |angle| <= pi/2 by admission. Periodic Newton
// normalization limits FP32 amplitude drift.
struct SharedMixer {
    float c{1},s{},dc{1},ds{};
    void setup(int32_t hz,uint32_t rate){
        const float x=6.283185307179586f*float(hz)/float(rate),z=x*x;
        ds=x*(1.0f+z*(-1.0f/6+z*(1.0f/120+z*(-1.0f/5040+z*(1.0f/362880+z*(-1.0f/39916800+z/6227020800.0f))))));
        dc=1.0f+z*(-1.0f/2+z*(1.0f/24+z*(-1.0f/720+z*(1.0f/40320+z*(-1.0f/3628800+z/479001600.0f)))));
    }
    inline void apply(float& i,float& q){
        const float a=i*c+q*s;
        q=q*c-i*s;i=a;
        const float next=c*dc-s*ds;
        s=s*dc+c*ds;c=next;
    }
    void normalize(){
        const float gain=0.5f*(3.0f-(c*c+s*s));
        c*=gain;s*=gain;
    }
};
#endif
template<class Reader,class Block=bm::Block>
#if defined(NEPTUN_A09_SPLIT_PIPELINE) && defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
bool measure(Workspace& ws,Reader read,uint64_t width,Block& out,int32_t center_bin=0,uint32_t* rail_count=nullptr,uint32_t rate=fs,rf_diag::Stats* diag=nullptr,bool decimate=false
#if !defined(NEPTUN_RF_CAL_ROLE)
    ,simple_demod::Visit* pcm=nullptr,simple_demod::Mode audio_mode=simple_demod::Mode::Off,int32_t shared_hz=0,
    const rf_diag::Stats* raw=nullptr
#endif
    ){
#if !defined(NEPTUN_RF_CAL_ROLE)
    if(pcm)pcm->discard();
#endif
    if(rail_count)*rail_count=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
    const uint32_t max_width=rate==fs?band_plan::centered_full_rate_width:rate/2;
#else
    const uint32_t max_width=rate/2;
#endif
    if((rate!=5000000&&rate!=10000000&&rate!=fs)||width<
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_D16_FS_HOST))
       // Fixed group Fs retains the 5 MS/s physical filter floor. Even
       // at 20 MS/s warm-up <= 615, below 2048 raw samples.
       19532u
#else
       (rate+255)/256
#endif
       ||width>max_width||
       (center_bin!=0&&center_bin!=256&&center_bin!=-256)||(center_bin&&width>rate/5))return false;
    // Width is already validated: 6*rate+width fits uint32_t.
    if(decimate&&!can_decimate(width,rate,center_bin))return false;
#if !defined(NEPTUN_RF_CAL_ROLE)
    SharedMixer mixer;
    if(shared_hz){
        if(width>rate/2||center_bin||decimate||shared_hz>int32_t(rate/4)||shared_hz< -int32_t(rate/4))return false;
        const uint32_t distance=uint32_t(shared_hz<0?-shared_hz:shared_hz);
        if(distance>rate/4-(uint32_t(width)+1u)/2u)return false;
        mixer.setup(shared_hz,rate);
    }
#endif
    const auto w=uint32_t(width);
    const uint32_t dsp_rate=decimate?rate/2:rate;
    const unsigned total=decimate?fir_count:n;
    const unsigned skip=warmup_validated(w,dsp_rate);
    if(skip>=total)return false;
    if(ws.width!=w||ws.rate!=dsp_rate){
        const float k=prewarp(1.57079632679f*float(w)/float(dsp_rate));
        const float k2=k*k;
        ws.first.setup(k,k2,1.847759065f);
        ws.second.setup(k,k2,0.765366865f);
        ws.width=w;ws.rate=dsp_rate;
    }else{
        ws.first.reset();ws.second.reset();
    }
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D3_HOST))
    // Only the keyed coefficients survive a block boundary. Keep the
    // working delays local and expose both terminal states on every result.
    Section first{ws.first.b,ws.first.a1,ws.first.a2};
    Section second{ws.second.b,ws.second.a1,ws.second.a2};
#endif
    uint32_t rails=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
    // This snapshot is owned by the caller's already qualified immutable IQ source.
    // Copy ONLY raw diagnostics. Filter state, channel moments and timing stay local.
    if(raw){
        rails=raw->rails;
        if(diag){
            diag->sum_i=raw->sum_i;diag->sum_q=raw->sum_q;
            diag->sum_power=raw->sum_power;diag->peak_power=raw->peak_power;
        }
#if defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_IQ_HOST)
    }else{
        // The native reader indexes a completed, immutable C8 block. Count
        // even the warm-up and skipped FIR samples, once per physical block.
        int32_t si=diag?diag->sum_i:0,sq=diag?diag->sum_q:0;
        uint32_t sum=diag?diag->sum_power:0,peak=diag?diag->peak_power:0;
        for(unsigned k=0;k<n;++k){
            const auto v=read(k);
            const int i=v.i,q=v.q;
            if(unsigned(i+127)>253u||unsigned(q+127)>253u)++rails;
            const uint32_t p=uint32_t(i*i+q*q);
            si+=i;sq+=q;sum+=p;
            if(p>peak)peak=p;
        }
        if(diag){
            diag->sum_i=si;diag->sum_q=sq;
            diag->sum_power=sum;diag->peak_power=peak;
        }
#endif
    }
#endif
    constexpr bool fractional=std::is_same<Block,fractional_moments::Block>::value;
    static_assert(fractional||std::is_same<Block,bm::Block>::value,"known moment representation");
#if !defined(NEPTUN_RF_CAL_ROLE)
    if constexpr(fractional){
        if(pcm&&!pcm->begin(audio_mode,dsp_rate,total-skip))pcm=nullptr;
    }else pcm=nullptr;
#endif
    Block block{};
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D5_HOST))
    // One block contains at most 2048 Q8 magnitudes, each <= 46341.
    // Keep the exact 32-bit sum local until the terminal state is stored.
    [[maybe_unused]] uint32_t envelope_sum=0;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D6_HOST))
    float power_limit=float(bm::max_power);
#endif
    static_assert(n%bm::chunk_count==0,"complete bounded chunks");
    // Widen once per chunk; no modulo or first-sample branch per IQ.
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_IQ_HOST))
    // Keep original chunk boundaries for mixer normalization. The indexed
    // FIR visits endpoints 30,32,...,2046 without polling discarded positions.
    // Each chunk has a first sample and ends on an exact stride boundary.
    static_assert(fir_first<bm::chunk_count && fir_first%2==0 &&
                  bm::chunk_count%2==0,"nonempty aligned IQ chunks");
    unsigned pos=decimate?fir_first:0;
    const unsigned stride=decimate?2:1;
    // FIR output j is at IQ position fir_first+2*j. Convert the warm-up
    // boundary once, keeping the existing raw chunk and mixer boundaries.
    const unsigned first_valid=decimate?fir_first+2*skip:skip;
    for(unsigned base=0;base<n;base+=bm::chunk_count){
        uint32_t squares=0;
        do{
            float i,q;
            // Only stride 1 reads direct IQ. Stride 2 takes the FIR path.
            // Reuse the step already live across the loop.
            if(stride&1u){
                const auto v=read(pos);
                i=v.i;q=v.q;
            }else{
#else
    for(unsigned base=0;base<n;base+=bm::chunk_count){
        uint32_t squares=0;
        for(unsigned pos=base;pos<base+bm::chunk_count;++pos){
            const auto v=read(pos);
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(!raw)
#endif
            {
                if(v.i==-128||v.i==127||v.q==-128||v.q==127)++rails;
                if(diag){const uint32_t p=uint32_t(int(v.i)*v.i+int(v.q)*v.q);
                    diag->sum_i+=v.i;diag->sum_q+=v.q;diag->sum_power+=p;
                    if(p>diag->peak_power)diag->peak_power=p;}
            }
            float i=v.i,q=v.q;
            unsigned sample_pos=pos;
            if(decimate){
                if(pos<fir_first||((pos-fir_first)&1u))continue;
#endif
                const auto z=fir_decimate2::output(read,pos);
                i=z.i;q=z.q;
#if defined(NEPTUN_RF_CAL_ROLE) || (!defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_G11_IQ_HOST))
                sample_pos=(pos-fir_first)/2;
#endif
            }
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(shared_hz)mixer.apply(i,q);
            else
#endif
            if(center_bin){
                // Exact Fs/8 mixer, 8 phases; no oscillator drift or table.
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_IQ_HOST))
                // The validated bin is +/-256. Bits 8..10 of the unsigned
                // product give (+/-pos) modulo eight. Keep the multiply here:
                // a second induction variable also costs work on direct IQ.
#if defined(__ARM_ARCH_7EM__)
                uint32_t phase;
                asm("mul %0, %1, %2\n\tubfx %0, %0, #8, #3" : "=r"(phase) : "r"(pos),"r"(uint32_t(center_bin)) : "cc");
#else
                const uint32_t product=pos*uint32_t(center_bin);
                const unsigned phase=(product>>8)&7u;
#endif
#else
                const unsigned phase=(center_bin>0?pos:0u-pos)&7u;
#endif
                if(phase&1){const float x=(i+q)*0.70710678118f;q=(q-i)*0.70710678118f;i=x;}
                if(phase&2){const float x=i;i=q;q=-x;}
                if(phase&4){i=-i;q=-q;}
            }
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D3_HOST))
            first.apply(i,q);second.apply(i,q);
#else
            ws.first.apply(i,q);ws.second.apply(i,q);
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_IQ_HOST))
            if(pos<first_valid)continue;
#else
            if(sample_pos<skip)continue;
#endif
            const float p=i*i+q*q;
            // A filter transient beyond the moment representation is invalid,
            // not an invented ADC rail. Continue raw diagnostics to block end.
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D6_HOST))
            // A sum of squares cannot be negative. The ordered upper
            // bound also rejects NaN and positive infinity.
            // After the first invalid power, no squared norm can pass.
            // Still advance both filters and finish the invalid visit.
            if(!(p<=power_limit)){power_limit=-1.0f;block.count=n;continue;}
#else
            if(!(p>=0&&p<=bm::max_power)){block.count=n;continue;}
            if(block.count>=n)continue;
#endif
            if constexpr(fractional){
                // Scale by an exact power of two. Round the magnitude
                // independently from the power; do not sqrt rounded power.
                const uint32_t power=uint32_t(p*65536.0f+0.5f);
#if defined(NEPTUN_A09_NATIVE_ENV_SQRT)
                // The preceding finite [0,max_power] guard already
                // excludes every invalid sqrt input. Keep Q8 rounding.
                const uint32_t env=uint32_t(compact_math::native_root_nonnegative(p)*256.0f+0.5f);
#else
                const uint32_t env=uint32_t(std::sqrt(p)*256.0f+0.5f);
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
                // Same warm, filtered IQ and already calculated envelope.
                // Audio failure cannot turn valid RF moments into NoData.
                if(pcm&&!pcm->push(i,q,p,env))pcm=nullptr;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D5_HOST))
                block.sum_power+=power;envelope_sum+=env;
#else
                ++block.count;block.sum_power+=power;block.sum_envelope+=env;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D6_HOST))
                // The Q8 envelope is at most 46341. Widen first so the
                // M4 can multiply and accumulate the same square in one UMLAL.
                block.sum_envelope_squared+=uint64_t(env)*env;
#else
                block.sum_envelope_squared+=uint64_t(env*env);
#endif
                if(power>block.peak_power)block.peak_power=power;
            }else{
                const uint32_t power=uint32_t(p+0.5f);
                const uint32_t env=bm::detail::envelope<bm::Path::FloatCorrected>(power);
                ++block.count;block.sum_power+=power;block.sum_q4+=env;
                squares+=env*env;
                if(power>block.peak_power)block.peak_power=power;
            }
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_IQ_HOST))
        }while((pos+=stride)<base+bm::chunk_count);
#else
        }
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(shared_hz)mixer.normalize();
#endif
        if constexpr(!fractional)block.sum_q4_squared+=squares;
    }
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D3_HOST))
    ws.first.i1=first.i1;ws.first.i2=first.i2;ws.first.q1=first.q1;ws.first.q2=first.q2;
    ws.second.i1=second.i1;ws.second.i2=second.i2;ws.second.q1=second.q1;ws.second.q2=second.q2;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D5_HOST))
    if constexpr(fractional){
        // On a valid visit the only skipped outputs are the warm-up.
        // Keep the invalid sentinel n sticky through all remaining samples.
        if(!block.count)block.count=total-skip;
    }
#endif
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_D5_HOST))
    if constexpr(fractional)block.sum_envelope=envelope_sum;
#endif
    if(rail_count)*rail_count=rails;
    if(diag){diag->rails=rails;diag->rate=rate;}
    const bool qualified=!rails&&block.count==total-skip&&valid(block);
#if !defined(NEPTUN_RF_CAL_ROLE)
    if(pcm)pcm->finish(qualified);
#endif
    if(!qualified)return false;
    out=block;return true;
}
}
