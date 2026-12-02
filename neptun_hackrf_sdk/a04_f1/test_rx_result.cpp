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
    assert(neptun_spectrum::empty(b));++checks;
    assert(neptun_rx_result::read(b)==Status::Invalid);++checks;
    for(unsigned v=1;v<=4;++v){
        for(auto& x:b)x=0;
        neptun_spectrum::Frame frame{};
        frame.seq=1;frame.tick=2;frame.fft_ticks=3;
        for(unsigned i=0;i<128;++i)frame.bars[i]=static_cast<uint8_t>(i%81);
        neptun_spectrum::publish(b,frame);
        const auto status=static_cast<Status>(v);
        neptun_rx_result::publish(b,status);
        assert(neptun_rx_result::read(b)==status);++checks;
        assert(neptun_rx_result::quiescent(status)==(v!=4));++checks;
        assert(!neptun_spectrum::empty(b));++checks;
        neptun_spectrum::Frame got{};
        assert(neptun_spectrum::read(b,got)&&got.seq==1&&got.tick==2&&got.fft_ticks==3);++checks;
        for(unsigned i=0;i<128;++i){assert(got.bars[i]==frame.bars[i]);++checks;}
        // Every single-bit error in the 8-byte committed result must be rejected.
        for(unsigned i=0;i<neptun_rx_result::bytes;++i){
            for(unsigned bit=0;bit<8;++bit){
                auto& x=b[neptun_rx_result::offset+i];
                x^=static_cast<uint8_t>(1u<<bit);
                assert(neptun_rx_result::read(b)==Status::Invalid);++checks;
                x^=static_cast<uint8_t>(1u<<bit);
            }
        }
    }
    std::printf("A04-F1 RX RESULT WIRE PASS: %u checks\n",checks);
}
