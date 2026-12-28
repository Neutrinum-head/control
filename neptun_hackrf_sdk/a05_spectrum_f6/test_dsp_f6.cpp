// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include <cassert>
#include <cstdio>
#include <algorithm>
#include <random>
#include <cstring>
#include <limits>
using namespace neptun_config_wire;
static neptun_target::Workspace ws{};
static neptun_dsp::Block work{};
static neptun_dsp::Power power{};
static uint8_t bins[2048]{};
static void transform(neptun_dsp::Block& x){
    neptun_dsp::Block y{};
    for(unsigned k=0;k<256;++k)y[k]=x[neptun_dsp::reverse8(k)];
    assert(neptun_measure_core::fft(y.data(),256));x=y;
}
// Isolate the previous FFT from the giant test function so that
// different whole-function optimization contexts do not obscure diagnosis.
static __attribute__((noinline)) void fft_previous_reference(neptun_measure_core::Complex* x,unsigned n){
    using neptun_measure_core::Complex;
     for(unsigned i=1,j=0;i<n;++i){
         unsigned bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;
         if(i<j)std::swap(x[i],x[j]);
     }
     for(unsigned len=2,k=0;len<=n;len<<=1,++k){
         const Complex root(neptun_target::roots[k][0],neptun_target::roots[k][1]);
         for(unsigned i=0;i<n;i+=len){
             Complex phase(1,0);
             for(unsigned j=0;j<len/2;++j){
                 const auto u=x[i+j],v=x[i+j+len/2]*phase;
                 x[i+j]=u+v;x[i+j+len/2]=u-v;phase*=root;
             }
         }
     }

}
// Positive-normal operation sequence reconstructed from CI82 ARM ELF
// __ieee754_logf (0x4ab4) and __ieee754_log10f (0x49f4), explicit FMA
// reproduces the target instruction order, not host libc's rounding.
static float f17_float(uint32_t x){float r;std::memcpy(&r,&x,4);return r;}
static uint32_t f17_bits(float x){uint32_t r;std::memcpy(&r,&x,4);return r;}
static float f17_log(float x){
    const uint32_t m=f17_bits(x)&0x7fffffu,adj=m+0x4afb20u;
    const int k=int(f17_bits(x)>>23)-127+int(adj>>23);
    const float z=f17_float(m|((adj&0x800000u)^0x3f800000u))-1.f;
    const float hi=f17_float(0x3f317180),lo=f17_float(0x3717f7d1);
    if(!((m+15u)&0x7ffff0u)){
        if(z==0)return k?std::fma(float(k),hi,float(k)*lo):0.f;
        const float r=(z*z)*std::fma(-z,f17_float(0x3eaaaaab),0.5f);
        return k?std::fma(float(k),hi,-(std::fma(-float(k),lo,r)-z)):z-r;
    }
    const float s=z/(2.f+z),zz=s*s,w=zz*zz;
    float a=std::fma(w,f17_float(0x3e178897),f17_float(0x3e3a3325));
    float b=std::fma(w,f17_float(0x3e1cd04f),f17_float(0x3e638e29));
    a=std::fma(a,w,f17_float(0x3e924925));b=std::fma(b,w,f17_float(0x3ecccccd));
    float R=std::fma(b,w,std::fma(a,w,f17_float(0x3f2aaaab))*zz);
    if(int32_t((0x35c288u-m)|(m-0x30a3d0u))>0){
        const float h=(z*0.5f)*z;R+=h;
        if(!k)return z-std::fma(-R,s,h);
        return std::fma(float(k),hi,-((h-std::fma(R,s,float(k)*lo))-z));
    }
    if(!k)return std::fma(-(z-R),s,z);
    return std::fma(float(k),hi,-(std::fma(z-R,s,-float(k)*lo)-z));
}
static unsigned f17_arm_boundary(float x){
    if(!(x>1e-8f))return 0;
    if(x>=1.f)return 80;
    const uint32_t b=f17_bits(x);const int k=int(b>>23)-127;
    const unsigned neg=k<0;const float y=float(k+int(neg));
    float l=f17_log(f17_float((b&0x7fffffu)|((127u-neg)<<23)))*f17_float(0x3ede5bd9);
    l=std::fma(y,f17_float(0x355427db),l);l=std::fma(y,f17_float(0x3e9a2080),l);
    const float q=std::fma(10.f,l,80.f);return q>0?unsigned(q+0.5f):0;
}
static void f17_exact_quantizer_test(){
    using namespace neptun_target;
    unsigned checked=0;
    for(unsigned i=0;i<80;++i){
        const float t=level_threshold[i];
        const uint32_t a=f17_bits(t*0.9989f),b=f17_bits(t*1.0011f),edge=exact_threshold_bits[i];
        assert(edge>a&&edge<b);
        assert(f17_arm_boundary(f17_float(edge-1u))==i&&f17_arm_boundary(f17_float(edge))==i+1);
        for(uint32_t x=a;x<=b;++x){
            const float p=f17_float(x);
            assert(quantize_exact_target(p)==f17_arm_boundary(p));++checked;
        }
    }
    // Every positive binary32 in the working interval, not merely the
    // endpoints of each exponent bucket. Count the complete domain.
    const uint32_t first=f17_bits(1e-8f)+1u,last=f17_bits(1.f);
    unsigned full=0;
    for(uint32_t x=first;x<last;++x){
        const float p=f17_float(x);
        assert(quantize_exact_target(p)==f17_arm_boundary(p));++full;
    }
    assert(full==223622024u);
    checked+=full;
    assert(quantize_exact_target(-1.f)==0&&quantize_exact_target(0.f)==0&&quantize_exact_target(1e-8f)==0);
    assert(quantize_exact_target(1.f)==80&&quantize_exact_target(std::numeric_limits<float>::infinity())==80);
    assert(quantize_exact_target(std::numeric_limits<float>::quiet_NaN())==0);
    std::printf("F17.3 CI82 ARM INSTRUCTION MODEL / EXACT QUANTIZER PASS: %u inputs\n",checked);
}
int main(){
 f17_exact_quantizer_test();
 unsigned checks=0;
 for(unsigned s=0;s<4;++s)for(unsigned w=0;w<3;++w)for(unsigned a=1;a<=8;a*=2){
    Request r{uint8_t(w),uint8_t(s),uint8_t(a),0};const unsigned n=size(r);
    unsigned captures=0;
    auto sample=[&](unsigned i){assert(i<2048);const double phase=2*neptun_measure_core::pi*19.0*i/n;
       return neptun_dsp::Complex(0.25f*float(std::cos(phase)),0.25f*float(std::sin(phase)));};
    assert(neptun_target::acquire(ws,bins,r,sample,transform,[&](){++captures;return true;}));
    assert(captures==(n*a>2048?a-1:0));assert(bins[n/2+19]==68&&bins[n/2-19]==0);++checks;
    if(n*a>2048){assert(!neptun_target::acquire(ws,bins,r,sample,transform,[](){return false;}));++checks;}
 }
 // Confirm power averaging, not coherent averaging of different phases.
 Request r{0,3,2,0};bool phase=false;
 assert(neptun_target::acquire(ws,bins,r,[&](unsigned i){
   const double x=2*neptun_measure_core::pi*19.0*i/2048;
   const float a=phase?-0.25f:0.25f;
   return neptun_dsp::Complex(a*float(std::cos(x)),a*float(std::sin(x)));
 },transform,[&](){phase=true;return true;}));
 assert(bins[1024+19]==68);
 uint8_t wire[512]{},copy[2048]{};
 for(unsigned shift=0;shift<4;++shift)for(unsigned delay=0;delay<3;++delay){
     Request q{0,uint8_t(shift),1,0,uint8_t(delay),true},received{};
     assert(publish(wire,42,q)&&read(wire,42,received)&&received.bulk&&received.settle==delay&&size(received)==size(q));
     for(unsigned i=0;i<size(q);++i)bins[i]=i%81;
     publish_bulk(wire,42,bulk_lo+4096,bins,size(q),123,7);
     Bulk v{};assert(read_bulk(wire,42,size(q),v)&&v.tick==123&&v.fft_ticks==7);
     assert(copy_bulk(wire,v,bins,copy));
     for(unsigned i=0;i<size(q);++i)assert(copy[i]==bins[i]);
     bins[0]^=1;assert(!copy_bulk(wire,v,bins,copy));bins[0]^=1;
     assert(!read_bulk(wire,43,size(q),v));
     assert(!bulk_address(bulk_hi-4,size(q))&&!bulk_address(bulk_lo-4,size(q))&&!bulk_address(bulk_lo+1,size(q)));
     auto bad=q;bad.settle=3;assert(!valid(bad));bad=q;bad.page=1;assert(!valid(bad));
 }
 // Independent double-reference differential tests of the target-only math.
 using namespace neptun_measure_core;
 double cos_error=0,weight_error=0,fft_error=0;
 for(unsigned i=0;i<2048;++i)
     cos_error=std::max(cos_error,std::abs(double(neptun_target::phase_cos(i))-std::cos(2*pi*i/2048)));
 assert(cos_error<4e-7);
 std::mt19937 rng(42);
 static Complex input[2048],reference[2048],optimized[2048];
 unsigned compared=0;
 for(unsigned n=256;n<=2048;n*=2)for(unsigned w=0;w<3;++w){
     const auto window=static_cast<Window>(w);
     for(unsigned i=0;i<n;++i)
         weight_error=std::max(weight_error,std::abs(double(neptun_target::window_weight(w,i*(2048u/n)))-weight(window,i,n)));
     ws.prepare(n,w);
     for(unsigned trial=0;trial<32;++trial){
         WindowInfo info{};assert(window_info(n,20000000,window,info));
         for(unsigned i=0;i<n;++i){
             input[i]=Complex((int(rng()%256)-128)/128.f,(int(rng()%256)-128)/128.f);
             if(trial<16){
                 const double x=2*pi*(trial+0.31)*i/n;
                 input[i]=Complex(float(.25*std::cos(x)),float(.25*std::sin(x)));
             }
             reference[i]=input[i]*float(weight(window,i,n));
             optimized[i]=input[i]*ws.weights[i];
         }
         assert(fft(reference,n)&&neptun_target::fft_target(optimized,n));
         const float s0=float(1.0/info.sum),s1=1.0f/(float(n)*(w==0?1.f:w==1?.5f:.21557895f));
         for(unsigned i=0;i<n;++i){
             const auto x=reference[i]*s0,y=optimized[i]*s1;
             fft_error=std::max(fft_error,double(std::abs(x-y)));
             assert(std::abs(int(neptun_dsp::quantize(std::norm(x)))-int(neptun_dsp::quantize(std::norm(y))))<=1);
             ++compared;
         }
     }
 }
 assert(weight_error<5e-7&&fft_error<2e-6&&compared==368640);
 std::printf("F4 SIZE DSP DIFFERENTIAL PASS: %u bins; cos %.9g weight %.9g FFT %.9g\n",compared,cos_error,weight_error,fft_error);
 // New stock FFT versus the same independent double-window/radix-2
 // reference. Keep the established complex and display tolerances.
 unsigned stock_compared=0;double stock_error=0,paired_error=0;
 static spec_an::dsp::CFloat stock[2048];
 for(unsigned n=256;n<=2048;n*=2)for(unsigned w=0;w<3;++w){
     const auto window=static_cast<Window>(w);
     ws.prepare(n,w);
     for(unsigned trial=0;trial<32;++trial){
         WindowInfo info{};assert(window_info(n,20000000,window,info));
         for(unsigned i=0;i<n;++i){
             input[i]=Complex((int(rng()%256)-128)/128.f,(int(rng()%256)-128)/128.f);
             if(trial<16){
                 const double x=2*pi*(trial+0.31)*i/n;
                 input[i]=Complex(float(.25*std::cos(x)),float(.25*std::sin(x)));
             }
             reference[i]=input[i]*float(weight(window,i,n));
         }
         assert(fft(reference,n));
         neptun_target::load_weighted(ws,0,n,[&](unsigned i){return input[i];});
         std::copy(ws.storage.general.work,ws.storage.general.work+n,stock);
         spec_an::dsp::fft(stock,ws.log2n,ws.sin_q);
         neptun_target::fft_qualified(ws);
         for(unsigned i=0;i<n;++i){
             const auto x=reference[i]*float(1.0/info.sum);
             const Complex y(ws.storage.general.work[i].re*ws.scale,ws.storage.general.work[i].im*ws.scale);
             const Complex old(stock[i].re*ws.scale,stock[i].im*ws.scale);
             paired_error=std::max(paired_error,double(std::abs(old-y)));
             assert(std::abs(int(neptun_dsp::quantize(std::norm(old)))-int(neptun_dsp::quantize(std::norm(y))))<=1);
             stock_error=std::max(stock_error,double(std::abs(x-y)));
             assert(std::abs(int(neptun_dsp::quantize(std::norm(x)))-int(neptun_dsp::quantize(std::norm(y))))<=1);
             ++stock_compared;
         }
     }
 }
 assert(stock_error<2e-6&&paired_error<2e-6&&stock_compared==368640);
 std::printf("F8 PAIRED STOCK FFT DIFFERENTIAL PASS: %u bins, error %.9g\n",stock_compared,paired_error);
 std::printf("F7 STOCK FFT DIFFERENTIAL PASS: %u bins; max normalized complex error %.9g\n",stock_compared,stock_error);
 // Simulate the split finite capture: read only while the raw buffer
 // is idle, arm after the entire load, and retire before the next read.
 // Exercise all configurations incl. failure to arm/retire.
 unsigned overlap_cases=0;
 for(unsigned shift=0;shift<4;++shift)for(unsigned avg:{1u,2u,4u,8u})for(unsigned win=0;win<3;++win){
     Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0};
     const unsigned n=size(q);
     const bool separate=n*avg>2048;
     unsigned block=0,reads=0,arms=0,ends=0,finals=0,loads=0;bool pending=false;
     auto sample=[&](unsigned i){
         assert(!pending&&i<2048);++reads;
         return Complex(float(int((i+block*17)%127)-63)/128.f,float(int((i+block*7)%123)-61)/128.f);
     };
     auto retire=[&](){assert(pending);pending=false;++ends;++block;return true;};
     auto arm=[&](bool more){
         assert(!pending&&reads==n);
         reads=0;++loads;
         if(more){pending=true;++arms;}
         return true;
     };
     assert(neptun_target::acquire(ws,bins,q,sample,transform,retire,
         neptun_target::NoPrefetch{},neptun_target::NoProgress{},arm,[&](){assert(!pending&&loads==avg&&ends==arms);++finals;return true;}));
     assert(!pending&&arms==(separate?avg-1:0)&&ends==arms&&finals==1);
     std::copy(bins,bins+n,copy);
     block=0;reads=0;
     assert(neptun_target::acquire(ws,bins,q,sample,transform,[&](){++block;return true;}));
     assert(std::equal(bins,bins+n,copy));
     if(separate){
         block=0;reads=0;
         assert(!neptun_target::acquire(ws,bins,q,sample,transform,[](){return true;},
             neptun_target::NoPrefetch{},neptun_target::NoProgress{},[](bool more){return !more;}));
         block=0;reads=0;
         assert(!neptun_target::acquire(ws,bins,q,sample,transform,[](){return false;}));
     }
     ++overlap_cases;
 }
 assert(overlap_cases==48);
 std::printf("F7 FINITE AVG OVERLAP CONTRACT HOST PASS: %u configurations\n",overlap_cases);
 unsigned f13_cases=0;
 for(unsigned trial=0;trial<16;++trial)
 for(unsigned avg:{1u,2u,4u,8u})for(unsigned win=0;win<2;++win){
     const auto source=[&](unsigned i){return Complex(float(int((i*13+trial*17)%256)-128)/128.f,float(int((i*7+trial*31)%256)-128)/128.f);};
     Request general{2,3,1,0};
     assert(neptun_target::acquire(ws,bins,general,source,transform,[](){return true;}));
     std::copy(bins,bins+2048,copy);
     Request legacy{uint8_t(win),0,uint8_t(avg),0};
     const unsigned base=2048-avg*256;
     neptun_window::measure(work,power,avg,win!=0,[&](unsigned j,unsigned i){return source(base+j*256+i);},transform);
     unsigned reads=0,transforms=0,releases=0;
     assert(neptun_target::acquire(ws,bins,legacy,[&](unsigned i){assert(!releases);++reads;return source(i);},
         [&](neptun_dsp::Block& b){++transforms;assert(transforms<avg||releases==1);transform(b);},[](){return true;},
         neptun_target::NoPrefetch{},neptun_target::NoProgress{},neptun_target::NoAfterLoad{},
         [&](){assert(reads==avg*256&&transforms==avg-1);++releases;return true;}));
     assert(releases==1&&transforms==avg&&ws.legacy_active);
     for(unsigned k=0;k<256;++k)assert(bins[k]==neptun_target::quantize_target(power[k]));
     assert(neptun_target::acquire(ws,bins,general,source,transform,[](){return true;}));
     assert(!ws.legacy_active&&std::equal(bins,bins+2048,copy));
     ++f13_cases;
 }
 assert(f13_cases==128);
 std::puts("F13 SHARED WORKSPACE / NATIVE FFT256 EXACT LEVELS / EARLY RELEASE PASS");
 // F8 opt-in and independently sequence-checked quiet evidence.
 for(unsigned shift=0;shift<4;++shift)for(unsigned avg:{1u,2u,4u,8u})for(unsigned win=0;win<3;++win){
     Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0,1,true,false,false,true},v{};
     assert(publish(wire,42,q)&&read(wire,42,v)&&v.early&&!v.stream&&!v.reuse);
     q.stream=true;assert(!valid(q));q.stream=false;q.bulk=false;assert(!valid(q));
     session_status(wire,early_release_offset,42,neptun_rx_result::Status::Complete);
     assert(session_read(wire,early_release_offset,42)==neptun_rx_result::Status::Complete);
     assert(session_read(wire,early_release_offset,43)==neptun_rx_result::Status::Invalid);
     timing_publish(wire,42,{2,1,4,8});
     assert(session_read(wire,early_release_offset,42)==neptun_rx_result::Status::Complete);
     wire[early_release_offset+8]^=1;
     assert(session_read(wire,early_release_offset,42)==neptun_rx_result::Status::Invalid);
 }
 // Digest unrolling must remain byte-for-byte FNV compatible.
 for(unsigned count:{256u,512u,1024u,2048u}){
     for(unsigned k=0;k<count;++k)bins[k]=uint8_t(rng()%81);
     publish_bulk(wire,42,bulk_lo+4096,bins,count,123,7);
     auto* p=wire+neptun_spectrum::offset;
     uint32_t h=2166136261u;
     for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);
     h=neptun_spectrum::step(h,p[28]);
     for(unsigned i=0;i<count;++i)h=neptun_spectrum::step(h,bins[i]);
     Bulk v{};assert(read_bulk(wire,42,count,v)&&v.digest==h&&copy_bulk(wire,v,bins,copy));
 }
 std::puts("F8 FINITE RETUNE RELEASE AND EXACT BULK DIGEST HOST PASS");
 // F5 stream flag roundtrip and exact block plan across every FFT/AVG/window.
 for(unsigned shift=0;shift<4;++shift)for(unsigned avg:{1u,2u,4u,8u})
     for(unsigned win=0;win<3;++win)for(unsigned settle=0;settle<3;++settle){
         Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0,uint8_t(settle),true,true},v{};
         assert(publish(wire,42,q)&&read(wire,42,v)&&v.stream&&v.settle==settle);
         assert(stream_blocks(v)==(size(v)*avg>2048?avg:1));
         const unsigned total=stream_blocks(v);
         StreamCursor cursor{total};
         unsigned produced=1,consumed=0,early=0;
         for(unsigned i=0;i<total;++i){
             assert(cursor.used==i&&cursor.slot()==i%2);
             if(cursor.more()){
                 assert(cursor.next_slot()!=cursor.slot()&&produced==consumed+1);
                 ++produced; // DMA arm of alternate slot before FFT
             }else{assert(produced==total);++early;}
             ++consumed;
             assert(cursor.advance()==(i+1<total));
         }
         assert(early==1&&produced==total&&consumed==total);
         q.bulk=false;assert(!valid(q));q.bulk=true;q.stream=false;
         assert(publish(wire,42,q)&&read(wire,42,v)&&!v.stream&&stream_blocks(v)==0);
     }
 // F4-F1: poison the unused prefix by rejecting every access. All FFT/AVG/window
 // combinations must consume exactly the same tail and produce identical bins.
 for(unsigned shift=0;shift<4;++shift)for(unsigned avg:{1u,2u,4u,8u})for(unsigned win=0;win<3;++win){
     Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0,0,true,true};
     const unsigned count=stream_tail_samples(q),first=2048-count;
     assert(count==(size(q)*avg>2048?size(q):size(q)*avg));
     auto sample=[](unsigned i){return Complex(float(int(i%127)-63)/128.f,float(int(i%123)-61)/128.f);};
     assert(neptun_target::acquire(ws,bins,q,sample,transform,[](){return true;}));
     std::copy(bins,bins+size(q),copy);
     unsigned lo=2048,hi=0;
     assert(neptun_target::acquire(ws,bins,q,[&](unsigned i){assert(i>=first&&i<2048);lo=std::min(lo,i);hi=std::max(hi,i);return sample(i);},transform,[](){return true;}));
     assert(lo==first&&hi==2047&&std::equal(bins,bins+size(q),copy));
 }
 for(uint8_t reason:{0u,1u,2u,3u,4u,5u,6u,8u}){
     ring_diag_publish(wire,42,reason);assert(ring_diag_read(wire,42)==reason&&!ring_diag_read(wire,43));
     wire[ring_diag_offset+2]^=1;assert(!ring_diag_read(wire,42));wire[ring_diag_offset+2]^=1;
     wire[ring_diag_offset+8]^=1;assert(!ring_diag_read(wire,42));wire[ring_diag_offset+8]^=1;
 }
 std::puts("F4-F1 exact capture tail and ring failure wire HOST PASS: 48 configurations");
 // Verify actual DSP hooks run before reading the immutable block, and
 // recapture retires DMA before the next FFT. Compare bins to legacy path.
 for(unsigned shift=1;shift<4;++shift)for(unsigned avg:{2u,4u,8u})for(unsigned win=0;win<3;++win){
     Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0,0,true,true};
     if(stream_blocks(q)==1)continue;
     unsigned pos=0;bool armed=false,processing=false;
     auto sample=[&](unsigned i){
         assert(processing&&i<2048);
         return Complex(float(int((i+pos*13)%127)-63)/128.f,float(int((i*3+pos)%123)-61)/128.f);
     };
     assert(neptun_target::acquire(ws,bins,q,sample,transform,[&](){
         assert(armed&&processing);armed=false;processing=false;++pos;return true;
     },[&](unsigned j){assert(j==pos&&!armed&&!processing);armed=j+1<avg;processing=true;return true;}));
     assert(pos==avg-1&&!armed);
     std::copy(bins,bins+size(q),copy);
     pos=0;processing=true;
     assert(neptun_target::acquire(ws,bins,q,sample,transform,[&](){++pos;return true;}));
     assert(std::equal(bins,bins+size(q),copy));
 }
 assert(!pretune_settled(0,UINT32_MAX-1u)&&pretune_settled(1,UINT32_MAX-1u));
 assert(!pretune_settled(102,100)&&pretune_settled(103,100));
 // F5-F2 grant is sequence-specific; prefetched samples are one-shot.
 for(unsigned shift=0;shift<4;++shift)for(unsigned avg:{1u,2u,4u,8u})
     for(unsigned win=0;win<3;++win){
         Request q{uint8_t(win),uint8_t(shift),uint8_t(avg),0,0,true,true};
         Prefetch cache;unsigned slot=0;
         clear_grant(wire);assert(!granted(wire,42));
         grant(wire,42);assert(granted(wire,42)&&!granted(wire,43));
         wire[grant_offset+8]^=1;assert(!granted(wire,42));wire[grant_offset+8]^=1;
         cache.save(42,q,1);q.reuse=true;
         const bool eligible=size(q)*avg<=2048;
         assert(valid(q)==eligible);
         if(eligible){Request v{};assert(publish(wire,43,q)&&read(wire,43,v)&&v.reuse);}
         assert(cache.take(43,q,slot)==eligible);
         if(eligible)assert(slot==1);
         assert(!cache.take(43,q,slot));
         q.reuse=false;cache.save(42,q,1);assert(!cache.take(43,q,slot));
         q.reuse=eligible;cache.save(42,q,0);assert(!cache.take(44,q,slot));
         cache.save(42,q,1);q.window=uint8_t((win+1)%3);assert(!cache.take(43,q,slot));
         clear_grant(wire);assert(!granted(wire,42));
     }
 for(unsigned i=0;i<256;++i)bins[i]=i%81;
 publish_bulk(wire,42,bulk_lo+4096,bins,256,10,3,3);
 {Bulk b{};assert(read_bulk(wire,42,256,b)&&b.flags==3&&copy_bulk(wire,b,bins,copy));
  wire[neptun_spectrum::offset+28]^=1;assert(!copy_bulk(wire,b,bins,copy));}
 std::printf("F5 STREAM WIRE AND BLOCK PLAN PASS: 144 configurations; ping-pong DSP equivalence PASS; intertile grant/cache PASS\n");
 // Read-only finite RX profiling: stale/corrupt timings cannot qualify.
 Timing timing{2,1,4,8},actual{};
 timing_publish(wire,42,timing);assert(timing_read(wire,42,actual)&&actual.dsp==4&&!timing_read(wire,43,actual));
 wire[profile_offset+12]^=1;assert(!timing_read(wire,42,actual));wire[profile_offset+12]^=1;
 timing_publish(wire,42,{2,5,5,8});assert(!timing_read(wire,42,actual));
 timing_publish(wire,42,timing);assert(timing_read(wire,42,actual));
 Profile profile;profile.add(10,14,1,actual,true);profile.add(12,16,1,actual,true);profile.finish(4);
 assert(profile.valid&&profile.latest[0]==110&&profile.latest[1]==20&&profile.latest[2]==10&&profile.latest[3]==40&&profile.latest[4]==90&&profile.latest[5]==20);
 profile.add(0,0,0,actual,false);profile.finish(0);assert(!profile.valid);
 profile.add(1,7,0,actual,true);profile.finish(0);assert(profile.valid);
 profile.reset();assert(!profile.valid&&!profile.count);
 std::puts("F4-F4 finite timing wire and sweep mean HOST PASS");
 // Compare every decision boundary, nextafter neighborhoods, monotonic
 // sweeps through the entire display range and random positive float bits.
 unsigned quant_checks=0;
 auto check_quant=[&](float p){
     assert(neptun_target::quantize_target(p)==neptun_dsp::quantize(p));++quant_checks;
 };
 for(unsigned i=0;i<80;++i){
     const float t=neptun_target::level_threshold[i];
     float below=t,above=t;
     for(unsigned j=0;j<256;++j){
         check_quant(below);check_quant(above);
         below=std::nextafter(below,0.0f);above=std::nextafter(above,1.0f);
     }
     for(int j=-2000;j<=2000;++j)check_quant(t*(1.0f+j*0.000001f));
 }
 for(unsigned i=0;i<=80000;++i)check_quant(float(std::pow(10.0,-8.0+double(i)/10000.0)));
 for(unsigned i=0;i<250000;++i){
     uint32_t bits=uint32_t(rng())&0x7fffffffu;float p;std::memcpy(&p,&bits,sizeof(p));check_quant(p);
 }
 check_quant(-1.f);check_quant(0.f);check_quant(1e-8f);check_quant(1.f);
 check_quant(std::numeric_limits<float>::infinity());check_quant(std::numeric_limits<float>::quiet_NaN());
 // Exact shared recurrence against the previous target FFT on C8 signals.
 for(unsigned n=256;n<=2048;n*=2)for(unsigned trial=0;trial<16;++trial){
     for(unsigned i=0;i<n;++i)reference[i]=optimized[i]=Complex((int(rng()%256)-128)/128.f,(int(rng()%256)-128)/128.f);
     fft_previous_reference(reference,n);
     assert(neptun_target::fft_target(optimized,n));
     for(unsigned i=0;i<n;++i){
         if(reference[i]!=optimized[i]){
             std::fprintf(stderr,"F4-F5 exact FFT mismatch N=%u trial=%u bin=%u old=(%a,%a) new=(%a,%a) normalized_abs=%g\n",n,trial,i,double(reference[i].real()),double(reference[i].imag()),double(optimized[i].real()),double(optimized[i].imag()),double(std::abs(reference[i]-optimized[i]))/n);
             assert(reference[i]==optimized[i]);
         }
     }
 }
 std::printf("F4-F5 shared FFT phase exact HOST PASS; level quantizer equivalence: %u checks\n",quant_checks);
 std::printf("F6 POWER AVERAGING AND F4 BULK HOST PASS: %u DSP checks\n",checks);
}
