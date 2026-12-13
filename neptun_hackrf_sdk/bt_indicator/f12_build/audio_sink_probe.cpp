// SPDX-License-Identifier: GPL-2.0-or-later
#include "f12_audio_sink_m4.hpp"
using namespace neptun::f12;
// Compile-only native evidence, never registered or executed by the application.
unsigned f12_native_audio_submit(audio::Session& s,bool owner,bool clock){return unsigned(audio::native_sink::submit(s,owner,clock));}
bool f12_native_audio_release(){return audio::native_sink::released();}
bool f12_native_audio_feed(audio::Session& s,const BlockKey& key,const BlockEvidence& evidence,const uint16_t* samples,bool continuous){
    if(!samples||!s.begin(key,continuous,true))return false;
    for(unsigned i=0;i<key.count;++i)if(!s.push(samples[i]))return false;
    return s.finish(evidence);
}
