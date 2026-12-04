// SPDX-License-Identifier: GPL-2.0-or-later
// Standalone compile-only resource attribution; no RF, IPC or device access.
#include "../a08_4/channel_state.hpp"
namespace c=neptun_indicator::channel;
namespace bm=neptun_indicator::bounded;
extern "C" {
// Read-only object symbols encode target ABI sizes, not runtime allocations.
extern const unsigned char size_state[sizeof(c::State)]={};
extern const unsigned char size_settings[sizeof(c::Settings)]={};
extern const unsigned char size_snapshot[sizeof(c::Snapshot)]={};
extern const unsigned char size_measurement[sizeof(c::Measurement)]={};
bool probe_config(c::State& s,const c::Settings& cfg,neptun_core::Hz lo,neptun_core::Hz hi){
    return s.configure(cfg,lo,hi);
}
bool probe_run(c::State* s,size_t n,bool on){return c::set_profile_running(s,n,on);}
bool probe_enable(c::State& s,bool on){return s.set_enabled(on);}
c::Publish probe_accept(c::State& s,const c::Measurement& m){return s.accept(m);}
c::Snapshot probe_snapshot(const c::State& s,uint64_t now){return s.snapshot(now);}
bool probe_begin(c::State& s){return s.begin_reference();}
bool probe_freeze(c::State& s){return s.freeze_reference();}
}
