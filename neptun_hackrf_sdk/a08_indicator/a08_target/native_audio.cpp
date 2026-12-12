// SPDX-License-Identifier: GPL-2.0-or-later
// Same-image laboratory tone backend. Not called by a registered application
// until codec ownership, callback retirement and full target gates are proven.
#include "audio_service.hpp"
#include "hal.h"
#include "audio_dma.hpp"
#include "portapack_dma.hpp"
namespace neptun_indicator::audio_service {
namespace {
constexpr auto& tx=lpc43xx::gpdma::channels[portapack::i2s0_tx_gpdma_channel_number];
constexpr auto& rx=lpc43xx::gpdma::channels[portapack::i2s0_rx_gpdma_channel_number];
static_assert(portapack::i2s0_tx_gpdma_channel_number!=portapack::sgpio_gpdma_channel_number,"separate TX");
}
// chSysLock protects CPU-side callback mutations against the stock DMA ISR.
// It does not halt DMA. Audible transitions and physical drain are not proven.
bool NativeBackend::begin(){
    chSysLock();
    if(claimed_||tx.is_enabled()||rx.is_enabled()){
        chSysUnlock();return false;
    }
    audio::dma::init_audio_out();
    claimed_=true;
    audio::dma::beep_stop();
    const bool ok=tx.is_enabled();
    chSysUnlock();return ok;
}
bool NativeBackend::tone(uint32_t hz,uint32_t rate){
    if(!valid_tone(hz,rate))return false;
    chSysLock();
    const bool ok=claimed_&&tx.is_enabled()&&!rx.is_enabled();
    if(ok)audio::dma::beep_start(hz,rate,0u);
    chSysUnlock();return ok;
}
bool NativeBackend::silence(){
    chSysLock();
    const bool ok=claimed_&&tx.is_enabled()&&!rx.is_enabled();
    if(ok)audio::dma::beep_stop();
    chSysUnlock();return ok;
}
bool NativeBackend::stop(){
    chSysLock();
    if(!claimed_||rx.is_enabled()){chSysUnlock();return false;}
    tx.disable();
    const bool ok=!tx.is_enabled();
    // No buffer/descriptor reuse or handler removal here: EN=0 alone
    // does not certify completion of an outstanding physical transfer.
    chSysUnlock();return ok;
}
bool NativeBackend::release(){
    // Owner has separately certified physical TX quiet before calling.
    chSysLock();
    if(!claimed_||tx.is_enabled()||rx.is_enabled()){chSysUnlock();return false;}
    audio::dma::beep_stop();
    tx.clear_interrupts();tx.set_handlers(nullptr,nullptr);
    claimed_=false;
    chSysUnlock();return true;
}
} // namespace neptun_indicator::audio_service

// Native command endpoint for the serialized lab owner. No implicit codec
// mute/rate or DMA quiet acknowledgement is invented here.
namespace neptun_indicator::audio_service {
bool apply_native_command(NativeService& service,Lease lease,uint16_t hz){
    if(hz)return service.tone(lease,hz)==Result::Ok;
    return service.silence(lease)==Result::Ok;
}
}
