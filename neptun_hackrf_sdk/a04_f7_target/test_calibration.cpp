// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_config.hpp"
#include "calibration.hpp"
#include "spectrum_wire.hpp"
#include "measurement_export.hpp"
#include <cassert>
#include <cstdio>
#include <string>
int main(){
    neptun_config::Channel c{};
    neptun_cal::Calibration cal{};
    neptun_cal::Diagnostic d{};
    d.ref.enabled=true;d.ref.khz=100000;d.ref.input_dbm=-50;
    d.seq=1;d.rate=20000000;d.tune_ok=true;d.peak_valid=true;
    d.peak_hz=100015625;d.dbfs=-31;
    assert(neptun_cal::near_reference(c,d)&&cal.add(c,d));
    assert(!cal.add(c,d));
    auto second=d;second.seq=3;second.ref.input_dbm=-70;second.dbfs=-46;
    assert(!cal.add(c,second));
    second.dbfs=-52;assert(cal.add(c,second));
    auto mid=d;mid.seq=5;mid.dbfs=-41;mid.ref.input_dbm=-60;
    int estimate=0;assert(cal.estimate10(c,mid,estimate)&&estimate==-595);
    auto wrong=mid;wrong.peak_hz+=500000;assert(!cal.estimate10(c,wrong,estimate));
    wrong=mid;wrong.dbfs=-55;assert(!cal.estimate10(c,wrong,estimate));
    auto gain=c;gain.lna=24;assert(!cal.estimate10(gain,mid,estimate));
    wrong=mid;wrong.ref.enabled=false;assert(!cal.estimate10(c,wrong,estimate));
    wrong=mid;wrong.tune_ok=false;assert(!cal.estimate10(c,wrong,estimate));
    neptun_spectrum::Frame f{};f.seq=mid.seq;uint8_t bins[256]{};
    std::string csv;auto sink=[&](const char* p,unsigned n){csv.append(p,n);return true;};
    assert(neptun_export::encode(sink,c,f,bins,&mid,&cal));
    assert(csv.find("frequency_residual_hz,15625\r\n")!=std::string::npos);
    assert(csv.find("peak_estimate_dbm_x10,-595\r\n")!=std::string::npos);
    assert(csv.find("physical_lo,UNVERIFIED\r\n")!=std::string::npos);
    char line[]="CAL -000.0 dBm";neptun_cal::format_dbm10(estimate,line);
    assert(std::string(line)=="CAL -059.5 dBm");
    cal.clear();assert(!cal.estimate10(c,mid,estimate));
    std::puts("F7 REFERENCE AND TWO POINT CALIBRATION HOST PASS");
}
