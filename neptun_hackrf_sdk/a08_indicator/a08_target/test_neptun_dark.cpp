// SPDX-License-Identifier: GPL-2.0-or-later
#include "indicator_dark_ink.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
namespace uc=neptun::ui_common;
namespace p=uc::dark;
int main(){
    const uint16_t actual[]={p::background,p::panel,p::primary,p::muted,p::accent,p::time,p::success,p::selection,p::warning,p::danger,p::danger_panel,p::danger_focus,p::divider};
    const unsigned rgb[]={0x000000,0x18212b,0xf0f0f0,0xa0a8b0,0x55d6ed,0xffd54f,0x65dc85,0x23466a,0xffab40,0xf05252,0x782020,0xa02b2b,0x344352};
    for(unsigned i=0;i<13;++i){
        const auto v=rgb[i];
        assert(actual[i]==(((v>>19)&31)<<11|((v>>10)&63)<<5|((v>>3)&31)));
    }
    for(unsigned flags=0;flags<16;++flags){
        const bool enabled=flags&1,focus=enabled&&(flags&2),profile=flags&4,status=flags&8;
        for(auto normal:{p::primary,p::accent}){
            auto ink=uc::indicator_ink(enabled,focus,profile,status,normal,'O','N');
            assert(ink.bg==(focus?p::selection:enabled&&!profile?p::panel:p::background));
            assert(ink.fg==(enabled&&(profile||status)?p::success:normal));
            ink=uc::indicator_ink(enabled,focus,profile,status,normal,'O','F');
            assert(ink.fg==(enabled&&profile?p::success:enabled&&status?p::muted:normal));
        }
    }
    assert(uc::indicator_ink(true,false,false,true,p::primary,'M','U').fg==p::muted);
    assert(uc::indicator_ink(true,false,false,true,p::primary,'A','R').fg==p::success);
    assert(uc::indicator_ink(true,false,false,true,p::primary,'A','L').fg==p::primary);
    assert(uc::indicator_ink(true,false,false,false,p::primary,'O','F').fg==p::primary);
    assert(uc::button(false).bg==p::panel&&uc::button(true).bg==p::selection);
    std::puts("NEPTUN_DARK_PALETTE_PASS 13 exact RGB565 colors; 16 control flag combinations; state and editor separation");
}
