// SPDX-License-Identifier: GPL-2.0-or-later
#include "mayhem_ipc_adapter.hpp"
bool core_native_submit(neptun_ipc::NativeClient& c,const neptun_ipc::IndicatorRequest& r){return c.submit(r);}
bool core_native_collect(neptun_ipc::NativeClient& c,neptun_ipc::IndicatorResult& r,neptun_ipc::Status& s){return c.collect(r,s);}

#include "audio_client.hpp"
bool core_audio_acquire(neptun_audio::AudioClient& c,audio::Rate rate,bool stopped){return c.acquire(rate,stopped);}
bool core_audio_tone(neptun_audio::AudioClient& c,uint32_t hz){return c.tone(hz);}
bool core_audio_release(neptun_audio::AudioClient& c,bool quiet){return c.release(quiet);}
