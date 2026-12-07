// SPDX-License-Identifier: GPL-2.0-or-later
#include "rx_mailbox.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
int main(){
    uint8_t b[512]{}; b[0]=0x5a; b[511]=0x7e;
    const neptun_ipc::Identity id{0x1234567800000001ULL,9};
    uint16_t delay=0;
    assert(!rx_mailbox::publish(b,id,201));
    for(unsigned n=0;n<=200;++n){
        assert(rx_mailbox::publish(b,id,uint16_t(n)));
        assert(!rx_mailbox::publish(b,id,0));
        assert(!rx_mailbox::read(b,id,rx_mailbox::done,delay));
        assert(rx_mailbox::read(b,id,rx_mailbox::request,delay)&&delay==n);
        assert(!rx_mailbox::read(b,{id.epoch+65536,id.transaction},rx_mailbox::request,delay));
        for(unsigned i=1;i<rx_mailbox::bytes;++i){
            b[rx_mailbox::offset+i]^=1;
            assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay));
            b[rx_mailbox::offset+i]^=1;
        }
        assert(rx_mailbox::finish(b,id)&&!rx_mailbox::finish(b,id));
        assert(rx_mailbox::read(b,id,rx_mailbox::done,delay)&&delay==n);
        assert(!rx_mailbox::clear(b,{id.epoch,id.transaction+1}));
        assert(rx_mailbox::clear(b,id)&&!rx_mailbox::clear(b,id));
        for(unsigned i=0;i<rx_mailbox::bytes;++i)assert(!b[rx_mailbox::offset+i]);
        assert(b[0]==0x5a&&b[511]==0x7e);
    }
    std::puts("A08_ASYNC_MAILBOX_HOST_PASS");
}
