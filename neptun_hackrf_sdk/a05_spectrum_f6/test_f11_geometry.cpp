// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <string>
#include <iostream>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "measurement_export.hpp"
// Host uses the same local Grid as the target overlay. The independent
// original Grid comparison remains in test_footprint_equivalence.cpp.
#define neptun_module f11_legacy_test_module
#include "../spectrum_module/spectrum_module.hpp"
#undef neptun_module
#include "spectrum_module_f6.hpp"
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#include "csv_view.hpp"
#include "csv_wire.hpp"
#include "csv_service.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
#include "calibration_record.hpp"
#include "narrow_plan.hpp"
int main(){
 using namespace neptun_config;
 unsigned cases=0;
 for(unsigned span=1;span<=625;++span)for(unsigned sh=0;sh<4;++sh){
    Channel c;c.start_khz=7099000;c.stop_khz=c.start_khz+span;c.fft_shift=sh;
    const unsigned s=narrow_shift(c),n=fft_size(c);
    const auto plan=neptun_f11::plan(span*1000,n);
    assert(plan.valid()&&plan.shift==s&&physical_rate(c,s)==2500000);
    neptun_module::Grid g;neptun_module::Tile tile;
    assert(g.configure_narrow(c.start_khz,c.stop_khz,n,s)&&g.count()==1&&g.tile(0,tile)&&tile.center_hz==center(c));
    for(unsigned k=0;k<n;++k){
        const auto offset=neptun_f11::bin_offset_units(plan,k);
        const auto actual=g.bin(tile,k)-tile.center_hz*2048;
        assert(actual*512-offset>=-256&&actual*512-offset<=256);
        const bool inside=offset>=-int64_t(span)*500*neptun_f11::frequency_units&&offset<int64_t(span)*500*neptun_f11::frequency_units;
        assert(inside==measured_bin_included(c,k,s)&&inside==(k>=tile.first&&k<tile.end));
        ++cases;
    }
    assert(deadline_ms(c,s)>=3000u&&deadline_ms(c,0)==3000u);
 }
 assert(cases==2400000u);
 for(unsigned span:{1u,12u,25u,300u,625u}){
    Channel c;c.start_khz=100000;c.stop_khz=c.start_khz+span;c.fft_shift=3;
    const unsigned s=narrow_shift(c);
    neptun_cal::Diagnostic d;d.dsp_shift=s;d.rate=physical_rate(c,s);d.seq=1;d.model_ok=d.peak_valid=true;d.ref.enabled=true;d.ref.khz=c.start_khz+span/2;d.ref.input_dbm=-40;d.peak_hz=int64_t(d.ref.khz)*1000;d.dbfs=-30;
    neptun_cal::Calibration cal;assert(cal.add(c,d));++d.seq;d.ref.input_dbm=-50;d.dbfs=-40;assert(cal.add(c,d));
    neptun_a05::CalibrationRecord record;neptun_cal::Calibration restored;
    assert(neptun_a05::encode_calibration(record,1,cal)&&record.bytes[3]=='2'&&neptun_a05::decode_calibration(record,restored)&&restored.dsp_shift==s);
    int dbm=0;assert(restored.estimate10(c,d,dbm)&&dbm==-500);
    auto legacy=d;legacy.dsp_shift=0;legacy.rate=sample_rate(c);assert(!restored.compatible(c,legacy));
    uint8_t bins[2048]{};for(unsigned k=0;k<2048;++k)bins[k]=k%81;
    neptun_spectrum::Frame frame{};frame.seq=1;
    std::string data;auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};
    assert(neptun_export::encode(sink,c,frame,bins,&d,&restored));
    assert(data.find("NEPTUN_SPECTRUM_CSV,8\r\n")==0);
    neptun_a05::SavedTrace trace;neptun_a05::CsvDecoder decoder(trace);
    assert(decoder.feed(data.data(),data.size())&&decoder.finish()&&trace.compatible(c,d.rate,s)&&!trace.compatible(c,d.rate));
    neptun_csv_wire::Packet meta{};neptun_csv_wire::encode_meta(trace,meta);
    neptun_a05::SavedTrace other;assert(meta.n==21&&meta.data[0]==1&&neptun_csv_wire::decode_meta(other,meta)&&other.dsp_shift==s);
    meta.data[20]=0;assert(!neptun_csv_wire::decode_meta(other,meta));
    const std::string key="dsp_decimation_shift,";
    const auto pos=data.find(key);assert(pos!=std::string::npos);
    auto bad=data;bad[pos+key.size()]='0';decoder.restart();assert(!decoder.feed(bad.data(),bad.size()));
    neptun_config_wire::Request req{c.hann,c.fft_shift,c.average,0,0,true};req.narrow_shift=s;
    uint8_t wire[512]{};neptun_config_wire::Request got{};
    assert(neptun_config_wire::publish(wire,1,req)&&neptun_config_wire::read(wire,1,got)&&got.narrow_shift==s);
    req.early=true;assert(!neptun_config_wire::publish(wire,2,req));
 }
 std::cout<<"F11 geometry: "<<cases<<" bins; hybrid CSV/calibration/IPC compatibility PASS\n";
}
