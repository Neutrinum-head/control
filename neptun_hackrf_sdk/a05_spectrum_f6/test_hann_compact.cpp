// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstring>
#include <cstdio>
#include "windowed_spectrum_f6.hpp"
#define neptun_window previous_window
#include "../a04_f6/windowed_spectrum.hpp"
#undef neptun_window
int main(){
    for(unsigned i=0;i<256;++i){
        const float a=neptun_window::coefficient(i),b=previous_window::hann[i];
        assert(!std::memcmp(&a,&b,sizeof(float)));
    }
    // Compare the complete legacy measurement path byte-for-byte with an
    // identical deterministic transform stub and input, all block counts.
    neptun_dsp::Block a{},b{};neptun_dsp::Power x{},y{};
    auto sample=[](unsigned j,unsigned k){
        return neptun_dsp::Complex{float(int((k*7+j*13)%251)-125)/128.f,
            float(int((k*11+j*17)%253)-126)/128.f};
    };
    auto transform=[](neptun_dsp::Block& z){for(unsigned i=0;i<128;++i){
        auto t=z[i];z[i]=t+z[i+128];z[i+128]=t-z[i+128];
    }};
    for(unsigned n=1;n<=8;n*=2)for(bool win:{false,true}){
        neptun_window::measure(a,x,n,win,sample,transform);
        previous_window::measure(b,y,n,win,sample,transform);
        assert(!std::memcmp(x.data(),y.data(),sizeof(x)));
    }
    std::puts("F6 HANN COEFFICIENT AND LEGACY POWER BIT-EXACT PASS");
}
