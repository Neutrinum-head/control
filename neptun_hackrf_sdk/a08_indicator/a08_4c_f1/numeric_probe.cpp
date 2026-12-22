// SPDX-License-Identifier: GPL-2.0-or-later
#include "compact_numeric.hpp"
namespace n=neptun_indicator::numeric;
namespace p=neptun_indicator::presentation;
#if defined(PROBE_M0)
n::Text probe_text(p::Db10 value){return n::format(value);}
bool probe_audio(uint32_t lo,uint32_t hi,uint32_t vol,bool enabled,n::AudioOptions& out){return n::audio_options(lo,hi,vol,enabled,out);}
extern const unsigned char size_row[sizeof(p::Row)]={};
extern const unsigned char size_record[sizeof(p::Record)]={};
extern const unsigned char size_audio[sizeof(n::AudioOptions)]={};
#else
n::Scalar probe_ratio(float value,float ref){return n::ratio_db(value,ref);}
n::Scalar probe_interpolate(float old,float target,float seconds,float tau){return n::interpolate(old,target,seconds,tau);}
p::Db10 probe_decimal(n::Scalar value){return n::decimal(value);}
#endif
