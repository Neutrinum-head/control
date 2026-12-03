// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include <cassert>
#include <cstdio>
int main(){
    neptun_config::Channel c{};
    assert(neptun_config::valid(c)&&neptun_config::center(c)==99000000u);
    assert(c.start_khz==89000&&c.stop_khz==109000&&c.step_khz==1000&&c.lna==16&&c.vga==16&&
           c.amp==0&&c.hann==0&&c.average==1&&c.depth==80);
    neptun_config::Channel copy=c;
    copy.lna=24;copy.hann=1;
    assert(c.lna==16&&c.hann==0&&neptun_config::valid(copy));
    c=copy;
    assert(c.lna==24&&c.hann==1&&neptun_config::valid(c));
    unsigned checks=0;
    for(unsigned field=0;field<10;++field)for(int direction=-1;direction<=1;direction+=2)
        for(unsigned j=0;j<128;++j){neptun_config::edit(c,field,direction);assert(neptun_config::valid(c));++checks;}
    c=neptun_config::Channel{};
    c.step_khz=1000000;
    for(unsigned j=0;j<20;++j)neptun_config::edit(c,8,1);
    assert(c.stop_khz==7100000u&&neptun_config::center(c)==7090000000LL);
    assert(neptun_config::bar_hz(c,127)>4294967295LL);
    for(unsigned k=0;k<128;++k)if(neptun_config::included(c,k))assert(neptun_config::xpixel(c,k)<=197u);
    for(unsigned j=0;j<20;++j)neptun_config::edit(c,8,-1);
    assert(c.start_khz==0&&c.stop_khz==20000);
    c.stop_khz=2000;assert(neptun_config::valid(c)&&neptun_config::bar_hz(c,0)<0);
    assert(!neptun_config::included(c,0)&&!neptun_config::included(c,127));
    c.start_khz=4286000;c.stop_khz=4306000;
    assert(neptun_config::valid(c)&&neptun_config::center(c)==4296000000LL);
    for(unsigned k=0;k<128;++k)if(neptun_config::included(c,k))assert(neptun_config::xpixel(c,k)<=197u);
    // Real editor acceptance: endpoints can be temporarily inconsistent.
    neptun_config::Channel applied{},draft=applied;
    draft.step_khz=100000;
    for(unsigned j=0;j<3;++j)neptun_config::edit_draft(draft,0,1);
    assert(draft.start_khz==389000u&&draft.stop_khz==109000u&&!neptun_config::valid(draft));
    draft.step_khz=1000;
    for(unsigned j=0;j<44;++j)neptun_config::edit_draft(draft,0,1);
    assert(draft.start_khz==433000u&&applied.start_khz==89000u);
    draft.step_khz=100000;
    for(unsigned j=0;j<3;++j)neptun_config::edit_draft(draft,1,1);
    draft.step_khz=1000;
    for(unsigned j=0;j<34;++j)neptun_config::edit_draft(draft,1,1);
    assert(neptun_config::valid(draft)&&draft.stop_khz==443000u);
    assert(neptun_config::center(draft)==438000000LL);
    assert(!neptun_config::same_settings(applied,draft));
    applied=draft;
    draft.step_khz=1000000u;
    for(unsigned j=0;j<8;++j)neptun_config::edit_draft(draft,0,1);
    assert(draft.start_khz==7100000u&&!neptun_config::valid(draft));
    draft=applied;assert(neptun_config::same_settings(applied,draft));
    draft.step_khz=1000000u;
    neptun_config::edit_draft(draft,0,-1);
    assert(draft.start_khz==0&&!neptun_config::valid(draft));
    neptun_config::edit_draft(draft,1,-1);
    assert(draft.stop_khz==0&&!neptun_config::valid(draft));
    draft.step_khz=1000u;
    neptun_config::edit_draft(draft,1,1);neptun_config::edit_draft(draft,1,1);
    assert(neptun_config::valid(draft)&&draft.stop_khz==2000u);
    uint8_t b[512]{};
    for(uint32_t seq=1;seq<100;++seq)for(unsigned w=0;w<2;++w)for(unsigned n=1;n<=8;n*=2){
        assert(neptun_config_wire::publish(b,seq,w,n));uint8_t a=0,k=0;
        assert(neptun_config_wire::read(b,seq,a,k)&&a==w&&k==n);++checks;
        assert(!neptun_config_wire::read(b,seq+1,a,k));++checks;
        for(unsigned i=0;i<16;++i)for(unsigned bit=0;bit<8;++bit){
            auto& x=b[432+i];x^=uint8_t(1u<<bit);
            assert(!neptun_config_wire::read(b,seq,a,k));x^=uint8_t(1u<<bit);++checks;
        }
    }
    assert(!neptun_config_wire::publish(b,1,2,1));
    assert(!neptun_config_wire::publish(b,1,0,3));
    neptun_rx_result::clear_owned(b);assert(neptun_spectrum::empty(b));
    std::printf("F6 CONFIG HOST PASS: %u checks\n",checks);
}
