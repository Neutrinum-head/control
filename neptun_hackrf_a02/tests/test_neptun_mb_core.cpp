#include "../src/neptun_mb_core.hpp"
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
using namespace neptun_mb;
static int passed = 0;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); ++passed; } while (0)

int main() {
    Scheduler s;
    std::array<std::int16_t,kSweepPoints> data{};
    for (std::size_t i=0;i<data.size();++i) data[i] = static_cast<std::int16_t>(-8000 + i);
    CHECK(kBandCount==5);
    CHECK(kBandDefs[0].label[0] == 'B');
    CHECK(sizeof(kBandDefs[0].label) == 8);
    CHECK(kBandDefs[4].label[0] == 'B');
    CHECK(kBandDefs[0].start_hz==832000000ULL);
    CHECK(kBandDefs[0].stop_hz==862000000ULL);
    CHECK(kBandDefs[1].start_hz==880000000ULL);
    CHECK(kBandDefs[1].stop_hz==915000000ULL);
    CHECK(kBandDefs[2].start_hz==1710000000ULL);
    CHECK(kBandDefs[2].stop_hz==1785000000ULL);
    CHECK(kBandDefs[3].start_hz==1920000000ULL);
    CHECK(kBandDefs[3].stop_hz==1980000000ULL);
    CHECK(kBandDefs[4].start_hz==2500000000ULL);
    CHECK(kBandDefs[4].stop_hz==2570000000ULL);
    CHECK(s.current_band()==0);
    CHECK(s.validity(0,0)==Validity::Unknown);
    CHECK(s.ingest(data.data(),0,160));
    CHECK(s.ingest(data.data(),160,320));
    CHECK(s.complete(true,1000));
    CHECK(s.snapshot(0).scan_count==1);
    CHECK(s.snapshot(0).dropped_count==0);
    CHECK(kCachedPoints==160);
    CHECK(sizeof(Scheduler)<2400);
    CHECK(s.snapshot(0).noise_floor_cdbfs >= data[0]);
    CHECK(s.snapshot(0).noise_floor_cdbfs <= data[80]);
    CHECK(s.snapshot(0).level_above_floor_db[159] > s.snapshot(0).level_above_floor_db[0]);
    CHECK(s.validity(0,2000)==Validity::Valid);
    CHECK(s.age_ms(0,2000)==1000);
    CHECK(s.validity(0,6001)==Validity::Stale);
    s.advance();
    CHECK(s.current_band()==1);
    CHECK(s.ingest(data.data(),0,100));
    CHECK(!s.complete(true,2000));
    CHECK(s.validity(1,2001)==Validity::Unknown);
    CHECK(s.snapshot(1).dropped_count==1);
    s.advance();
    CHECK(s.current_band()==2);
    CHECK(s.ingest(data.data(),0,320));
    CHECK(!s.complete(false,2000));
    CHECK(s.snapshot(2).dropped_count==1);
    s.advance();
    CHECK(s.current_band()==3);
    CHECK(s.ingest(data.data(),0,320));
    CHECK(s.complete(true,3000));
    s.advance();
    CHECK(s.current_band()==4);
    s.advance();
    CHECK(s.current_band()==0);
    CHECK(s.set_band_enabled(0,false));
    CHECK(s.validity(0,3500)==Validity::Disabled);
    s.advance();
    CHECK(s.current_band()==1);
    CHECK(!s.ingest(nullptr,0,320));
    CHECK(!s.ingest(data.data(),300,299));
    CHECK(!s.ingest(data.data(),320,321));
    CHECK(s.ingest(data.data(),0,320));
    CHECK(s.ingest(data.data(),80,160)); // overlap does not double-count
    CHECK(s.complete(true,4000));
    CHECK(s.validity(1,5000)==Validity::Valid);
    CHECK(s.snapshot(1).dropped_count==1);
    // Next incomplete sweep must not replace the most recent complete sample.
    s.advance(); s.advance(); s.advance(); s.advance();
    CHECK(s.current_band()==1);
    CHECK(s.ingest(data.data(),0,120));
    CHECK(!s.complete(true,4500));
    CHECK(s.snapshot(1).level_above_floor_db[159] > 0);
    CHECK(s.validity(1,4501)==Validity::Stale);
    // Timestamp wrap is handled as unsigned subtraction.
    CHECK(s.set_band_enabled(0,true));
    s.reset();
    CHECK(s.ingest(data.data(),0,320));
    CHECK(s.complete(true,UINT32_MAX-1000));
    CHECK(s.age_ms(0,500)==1501);
    CHECK(s.validity(0,500)==Validity::Valid);
    s.reset();
    CHECK(s.current_band()==0);
    CHECK(s.validity(0,100)==Validity::Unknown);
    std::cout << "HOST TEST PASS: " << passed << " assertions\n";
}
