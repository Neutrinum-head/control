// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <string>
#include <iostream>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "spectrum_module_f6.hpp"
#include "measurement_export.hpp"
#include "stream_export.hpp"
#include "reference_export_f6.hpp"
#include "reference_stream_f6.hpp"
int main(){
    neptun_config::Channel c;c.start_khz=100000;c.stop_khz=101000;c.fft_shift=3;
    neptun_spectrum::Frame f{};f.seq=1;f.tick=123;
    uint8_t bins[2048];for(unsigned i=0;i<2048;++i)bins[i]=i%81;
    std::string a,b;auto sa=[&](const char* p,unsigned n){a.append(p,n);return true;};
    auto sb=[&](const char* p,unsigned n){b.append(p,n);return true;};
    neptun_cal::Diagnostic diag;diag.ref.enabled=true;diag.ref.khz=100500;diag.ref.input_dbm=-40;
    diag.seq=1;diag.rate=neptun_config::sample_rate(c);diag.peak_hz=100500000;diag.dbfs=-30;diag.model_ok=diag.peak_valid=true;
    neptun_cal::Calibration cal;assert(cal.add(c,diag));diag.seq=2;diag.ref.input_dbm=-50;diag.dbfs=-40;assert(cal.add(c,diag));
    for(unsigned mode=0;mode<4;++mode){
        a.clear();b.clear();const auto* d=mode?&diag:nullptr;const auto* k=mode==3?&cal:nullptr;
        assert(neptun_export::encode(sa,c,f,bins,d,k)&&previous_export::encode(sb,c,f,bins,d,k));assert(a==b);
        if(mode==1)diag.ref.enabled=false;else if(mode==2)diag.ref.enabled=true;
    }
    c.start_khz=100000;c.stop_khz=500000;c.fft_shift=0;
    neptun_module::Grid g;assert(g.configure(100000000,500000000,7100000000LL,20000000,256,10000000));
    a.clear();b.clear();neptun_export::StreamCapture stream;previous_export::StreamCapture prior;
    assert(stream.begin(sa,g,c)&&prior.begin(sb,g,c));
    for(unsigned i=0;i<g.count();++i){assert(stream.append(sa,i,bins,256,2*i+1,2*i+2,100));assert(prior.append(sb,i,bins,256,2*i+1,2*i+2,100));}
    assert(stream.finish(sa)&&prior.finish(sb)&&a==b);
    // V7 differs in version and singleton seq; compare every generated row
    // with the independent reference's V6 output after substituting the version
    // and acquisition sequences. Existing full V5/V6 reference tests above remain.
    a.clear();b.clear();
    assert((stream.begin<decltype(sa),true>(sa,g,c))&&prior.begin(sb,g,c));
    for(unsigned i=0;i<g.count();++i){
        assert((stream.append<decltype(sa),true>(sa,i,bins,256,i+1,i+1,100)));
        assert(prior.append(sb,i,bins,256,2*i+1,2*i+2,100));
    }
    assert(stream.finish(sa)&&prior.finish(sb));
    auto expected=b;auto version=expected.find("CSV,6");assert(version!=std::string::npos);expected[version+4]='7';
    // Replace both sequence fields with the corresponding singleton tile sequence.
    auto start=expected.find("tile,bin,center_hz,nominal_hz,dbfs,first_seq,last_seq,m4_tick,limit\r\n");assert(start!=std::string::npos);
    start=expected.find('\n',start)+1;
    while(start<expected.size()&&expected[start]>='0'&&expected[start]<='9'){
        auto p=start;for(unsigned k=0;k<5;++k){p=expected.find(',',p);assert(p!=std::string::npos);++p;}
        const auto q=expected.find(',',p),end=expected.find(',',q+1);
        assert(q!=std::string::npos&&end!=std::string::npos);
        const auto singleton=std::to_string((std::stoul(expected.substr(p,q-p))+1u)/2u);
        expected.replace(p,end-p,singleton+","+singleton);
        start=expected.find('\n',start)+1;
    }
    assert(a==expected);
    std::cout<<"F18.3 V7 SHARED ROW INDEPENDENT BYTE ORACLE PASS\n";
    uint64_t r=1;for(unsigned i=0;i<30000;++i){
        r=(r*1664525u+1013904223u)%10000000000ULL;
        const int64_t v=i&1?-int64_t(r):int64_t(r);
        neptun_export::Line n;previous_export::Line o;n.s64(v);o.s64(v);
        assert(std::string(n.data,n.len)==std::string(o.data,o.len));
    }
#if defined(NEPTUN_F10E_PACKED_METADATA)
    // Packed metadata preserves signed and unsigned 32-bit words and
    // exact half-kHz fields, including RF endpoints above UINT32_MAX Hz.
    for(uint32_t v:{0u,1u,7100000u,14200000u,0x7fffffffu,0x80000000u,UINT32_MAX}){
        assert(neptun_export::metadata_value(v,0)==int64_t(v));
        assert(neptun_export::metadata_value(v,1)==int64_t(int32_t(v)));
        assert(neptun_export::metadata_value(v,2)==int64_t(v)*1000);
        assert(neptun_export::metadata_value(v,3)==int64_t(v)*500);
    }
#endif
    c.start_khz=7099000;c.stop_khz=7099001;c.fft_shift=3;
    f.seq=UINT32_MAX;f.tick=0x80000000u;
    a.clear();b.clear();
    assert(neptun_export::encode(sa,c,f,bins)&&previous_export::encode(sb,c,f,bins)&&a==b);
    std::cout<<"F10E SELECTED METADATA EXACT BYTE EQUIVALENCE PASS\n";
    std::cout<<"F6 CSV BYTE EQUIVALENCE AND DECIMAL HOST PASS\n";
}
