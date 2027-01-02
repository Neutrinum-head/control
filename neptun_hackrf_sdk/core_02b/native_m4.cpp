// SPDX-License-Identifier: GPL-2.0-or-later
#include "mayhem_ipc_adapter.hpp"
#include "audio_service.hpp"
bool core_native_accept(neptun_ipc::NativeProducer& p,neptun_ipc::IndicatorRequest& r){return p.accept(r);}
bool core_native_complete(neptun_ipc::NativeProducer& p,neptun_ipc::Status s,const neptun_ipc::IndicatorResult* r,bool q){return p.complete(s,r,q);}
neptun_audio::ToneStatus core_native_tone(uint32_t hz,bool owned,bool clock){return neptun_audio::play(hz,owned,clock);}
