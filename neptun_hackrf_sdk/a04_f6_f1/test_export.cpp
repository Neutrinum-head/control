// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "measurement_export.hpp"
#include "measurement.hpp"
#include <cassert>
#include <cstdio>
#include <string>
int main(){
    neptun_config::Channel c{};neptun_spectrum::Frame f{};f.seq=1;
    for(auto& v:f.bars)v=10;
    f.bars[70]=49;
    neptun_measure::Stats stats{};
    assert(neptun_measure::analyze(f.bars,stats,c)&&stats.peak==70&&stats.maximum==49);
    char pk[]="PK ~0000.0M -00dBFS";neptun_measure::format_peak(stats,pk,c);
    assert(std::string(pk)=="PK ~ 100.0M -31dBFS");
    char range[]="0000.000..0000.000M";neptun_measure::format_range(range,c);
    assert(std::string(range)=="  89.000.. 109.000M");
    char summary[]="M -00 L -00 R -00 D+00";neptun_measure::format_summary(stats,summary);
    assert(std::string(summary)=="M -70 L -70 R -31 D+39");
    std::string out;auto sink=[&out](const char* p,unsigned n){out.append(p,n);return true;};
    assert(neptun_export::encode(sink,c,f));
    assert(out.find("70,99976563,-31,1,NONE\r\n")!=std::string::npos);
    assert(out.find("END,128\r\n")!=std::string::npos);
    unsigned count=0;auto counter=[&](const char*,unsigned){++count;return true;};
    assert(neptun_export::encode(counter,c,f));
    for(unsigned fail=0;fail<count;++fail){unsigned calls=0;auto bad=[&](const char*,unsigned){return calls++!=fail;};
        assert(!neptun_export::encode(bad,c,f));
    }
    c.start_khz=7080000;c.stop_khz=7100000;out.clear();
    assert(neptun_export::encode(sink,c,f));
    assert(out.find("stop_hz,7100000000\r\n")!=std::string::npos);
    assert(out.find("center_hz,7090000000\r\n")!=std::string::npos);
    assert(neptun_measure::analyze(f.bars,stats,c));
    neptun_measure::format_peak(stats,pk,c);
    assert(std::string(pk)=="PK ~7091.0M -31dBFS");
    c.start_khz=0;c.stop_khz=2000;out.clear();
    assert(neptun_export::encode(sink,c,f));
    assert(out.find("0,-8960937,-70,0,NONE\r\n")!=std::string::npos);
    f.bars[0]=81;assert(!neptun_export::encode(sink,c,f));
    std::puts("F6 EXPORT HOST PASS");
}
