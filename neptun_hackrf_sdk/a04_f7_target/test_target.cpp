// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include "measurement_export.hpp"
#include "measurement.hpp"
#include <cassert>
#include <cstdio>
#include <string>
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
int main(){
    unsigned checks=0;
    uint8_t mem[512]{};
    neptun_config::Channel c{};
    neptun_spectrum::Frame f{};f.seq=1;
    for(unsigned s=0;s<4;++s)for(unsigned w=0;w<3;++w)for(unsigned a=1;a<=(8u>>s);a*=2){
        c.fft_shift=s;c.hann=w;c.average=a;
        assert(neptun_config::valid(c));
        Request r{uint8_t(w),uint8_t(s),uint8_t(a),0};
        const unsigned n=size(r);
        assert(neptun_target::acquire(ws,work,power,bins,r,[n](unsigned i){
            const double x=2*neptun_measure_core::pi*19.0*i/n;
            return neptun_dsp::Complex(0.25f*float(std::cos(x)),0.25f*float(std::sin(x)));
        },transform));
        assert(bins[n/2+19]==68&&bins[n/2-19]==0);++checks;
        assert(neptun_config::bin_hz(c,n/2)==99000000);
        assert(neptun_config::bin_hz(c,0)==89000000);++checks;
        Cursor cursor{};
        for(unsigned p=0;p<pages(r);++p){
            r.page=p;const uint32_t id=100+p;
            assert(publish(mem,id,r));Request q{};
            assert(read(mem,id,q)&&mode(q)==mode(r)&&q.page==p&&q.blocks==a);
            assert(!read(mem,id+1,q));++checks;
            for(unsigned j=0;j<16;++j){mem[offset+j]^=1;assert(!read(mem,id,q));mem[offset+j]^=1;++checks;}
            assert(p==0?cursor.begin(id,r):cursor.take(id,r));++checks;
            if(p)assert(!cursor.take(id,r));
        }
        std::string csv;auto sink=[&](const char* p,unsigned n){csv.append(p,n);return true;};
        assert(neptun_export::encode(sink,c,f,bins));
        assert(csv.find("END,"+std::to_string(n)+"\r\n")!=std::string::npos);
        assert(csv.find("reduction,NONE_FULL_BINS")!=std::string::npos);++checks;
        char line[]="PK 0000.000M -00dBFS";
        neptun_measure::format_full_peak(neptun_config::bin_khz(c,n/2+19),68,line);
        assert(std::string(line).find("-12dBFS")!=std::string::npos);++checks;
    }
    Request bad{2,3,2,0};assert(!valid(bad));
    bad={1,0,1,2};assert(!valid(bad));++checks;
    std::printf("F7 TARGET FULL BIN HOST PASS: %u checks\n",checks);
}
