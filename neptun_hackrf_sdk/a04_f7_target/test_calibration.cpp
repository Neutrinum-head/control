// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_config.hpp"
#include "calibration.hpp"
#include "spectrum_wire.hpp"
#include "measurement_export.hpp"
#include "range_capture.hpp"
#include "range_export.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <string>
int main(){
    neptun_config::Channel c{};
    neptun_cal::Calibration cal{};
    neptun_cal::Diagnostic d{};
    d.ref.enabled=true;d.ref.khz=100000;d.ref.input_dbm=-50;
    d.seq=1;d.rate=20000000;d.model_ok=true;d.peak_valid=true;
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
    wrong=mid;wrong.model_ok=false;assert(!cal.estimate10(c,wrong,estimate));
    neptun_spectrum::Frame f{};f.seq=mid.seq;uint8_t bins[256]{};
    std::string csv;auto sink=[&](const char* p,unsigned n){csv.append(p,n);return true;};
    assert(neptun_export::encode(sink,c,f,bins,&mid,&cal));
    assert(csv.find("frequency_residual_hz,15625\r\n")!=std::string::npos);
    assert(csv.find("peak_estimate_dbm_x10,-595\r\n")!=std::string::npos);
    assert(csv.find("physical_lo,UNVERIFIED\r\n")!=std::string::npos);
    assert(csv.find("model_readback_ok,1\r\n")!=std::string::npos);
    assert(csv.find("tune_api_status,UNAVAILABLE\r\n")!=std::string::npos);
    assert(csv.find("tune_api_ok,")==std::string::npos);
    char line[]="CAL -000.0 dBm";neptun_cal::format_dbm10(estimate,line);
    assert(std::string(line)=="CAL -059.5 dBm");
    cal.clear();assert(!cal.estimate10(c,mid,estimate));
    neptun_range::Plan plan{};
    assert(neptun_range::make_plan({89000000,150000000,10000000},c,plan));
    std::vector<uint8_t> output(neptun_range::required_bins(plan)),data(256,42);
    neptun_range::Snapshot sweep;
    assert(sweep.begin(plan,output.data(),output.size(),false));
    csv.clear();assert(!neptun_export::encode_range(sink,sweep));
    uint32_t seq=100;
    for(unsigned i=0;i<plan.tiles;++i){
        neptun_range::Tile t{};assert(neptun_range::tile(plan,i,t));
        neptun_range::Evidence ev{};ev.index=i;ev.programmed_center=t.center;
        ev.qualified_low=t.center-plan.width/2;ev.qualified_high=t.center+plan.width/2;
        ev.rate=20000000;ev.first_seq=seq;ev.last_seq=seq+1;seq+=2;
        ev.cfg=c;ev.model_ok=true;ev.complete=true;ev.coverage_qualified=false;
        assert(sweep.accept(ev,data.data(),data.size()));
    }
    csv.clear();assert(neptun_export::encode_range(sink,sweep));
    assert(csv.find("coverage,NOMINAL_UNQUALIFIED\r\n")!=std::string::npos);
    assert(csv.find("acquisition,SEQUENTIAL_NOT_SIMULTANEOUS\r\n")!=std::string::npos);
    assert(csv.find("END,"+std::to_string(output.size())+"\r\n")!=std::string::npos);
    std::puts("F7 REFERENCE CALIBRATION AND RANGE CSV HOST PASS");
}
