// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "spectrum_frame.hpp"
#include "dsp_fft.hpp"
namespace neptun_dsp {
inline void native_transform(Block& work){fft_c_preswapped(work,0,8);}
inline void synthetic_spectrum(Block& work,Power& out,bool mirror){
    spectrum(work,out,[mirror](std::size_t n){const auto v=synthetic(n);return mirror?Complex{v.real(),-v.imag()}:v;},native_transform);
}
}
