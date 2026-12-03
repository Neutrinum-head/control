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
    assert(c.start_mhz==89&&c.stop_mhz==109&&c.lna==16&&c.vga==16&&
           c.amp==0&&c.hann==0&&c.average==1&&c.depth==80);
    neptun_config::Channel copy=c;
    copy.lna=24;copy.hann=1;
    assert(c.lna==16&&c.hann==0&&neptun_config::valid(copy));
    c=copy;
    assert(c.lna==24&&c.hann==1&&neptun_config::valid(c));
    unsigned checks=0;
    for(unsigned field=0;field<8;++field)for(int direction=-1;direction<=1;direction+=2)
        for(unsigned j=0;j<128;++j){neptun_config::edit(c,field,direction);assert(neptun_config::valid(c));++checks;}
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
