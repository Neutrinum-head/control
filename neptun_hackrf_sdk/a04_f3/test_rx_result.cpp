// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include <cassert>
#include <cstdio>
#include <cstdint>
using neptun_rx_result::Status;
int main() {
    unsigned checks=0;
    uint8_t b[512]{};
    for(unsigned k=0;k<256;++k)b[k]=0x55;
    assert(neptun_spectrum::empty(b));++checks;
    assert(neptun_rx_result::read(b,1)==Status::Invalid);++checks;
    for(uint32_t seq=1;seq<=1000;++seq){
        for(unsigned v=1;v<=4;++v){
            neptun_spectrum::Frame frame{};
            frame.seq=seq;frame.tick=2;frame.fft_ticks=3;
            for(unsigned i=0;i<128;++i)frame.bars[i]=static_cast<uint8_t>(i%81);
            neptun_spectrum::publish(b,frame);
            const auto status=static_cast<Status>(v);
            neptun_rx_result::publish(b,seq,status);
            assert(neptun_rx_result::read(b,seq)==status);++checks;
            assert(neptun_rx_result::read(b,seq+1)==Status::Invalid);++checks;
            assert(neptun_rx_result::read(b,0)==Status::Invalid);++checks;
            assert(neptun_rx_result::quiescent(status)==(v!=4));++checks;
            neptun_spectrum::Frame got{};
            assert(neptun_spectrum::read(b,got)&&got.seq==seq);++checks;
            for(unsigned i=0;i<128;++i){assert(got.bars[i]==frame.bars[i]);++checks;}
            for(unsigned i=0;i<neptun_rx_result::bytes;++i){
                for(unsigned bit=0;bit<8;++bit){
                    auto& x=b[neptun_rx_result::offset+i];
                    x^=static_cast<uint8_t>(1u<<bit);
                    assert(neptun_rx_result::read(b,seq)==Status::Invalid);++checks;
                    x^=static_cast<uint8_t>(1u<<bit);
                }
            }
        }
    }
    neptun_rx_result::clear_owned(b);
    assert(neptun_spectrum::empty(b));++checks;
    assert(neptun_rx_result::read(b,1000)==Status::Invalid);++checks;
    for(unsigned i=0;i<256;++i){assert(b[i]==0x55);++checks;}
    std::printf("A04-F3 RX RESULT WIRE PASS: %u checks\n",checks);
}
