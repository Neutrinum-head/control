// SPDX-License-Identifier: GPL-2.0-or-later
// BT-local finite receive-only adapter for controlled laboratory signals.
// Retirement rule derived from SPECTRUM F11b rx_finite_f7.hpp
// blob a89622e7b681ba6b1bcd3e68ff3af5923f813601; old adapter stays immutable.
// Based on the pinned Mayhem SGPIO/GPDMA RX transfer conventions (GPL-2.0-or-later).
#pragma once
#include "ch.h"
#include "baseband.hpp"
#include "baseband_sgpio.hpp"
#include "gpdma.hpp"
#include "portapack_dma.hpp"

namespace neptun_rx {
namespace dma_hw = lpc43xx::gpdma;
enum class CaptureStatus : uint8_t { Complete, NoData, DmaError, OwnershipFault };
constexpr unsigned capture_samples = 2048;
static_assert(sizeof(baseband::sample_t) == 2, "C8 sample size");
static_assert(capture_samples * sizeof(baseband::sample_t) == 4096, "capture extent");

// This storage belongs exclusively to the single NME2 processor translation unit.
// Neither the interrupt nor the caller can restart a capture on its own.
alignas(4) static baseband::sample_t samples[capture_samples];
static baseband::SGPIO sgpio;
static constexpr auto& channel = dma_hw::channels[portapack::sgpio_gpdma_channel_number];
static constexpr uint32_t channel_mask = 1u << portapack::sgpio_gpdma_channel_number;
static constexpr uint32_t enable_active_mask = (1u << 0) | (1u << 17);
static volatile bool complete_irq = false;
static volatile bool error_irq = false;
static bool initialized = false;
static bool ownership_fault = false;

// PRALINE SGPIO10 is active-low stream enable. Upstream Mayhem #3405
// restores GPIO_OUT (4), GPIO_OE (0) on this pin. The pinned driver
// omits it on PRALINE; keep the correction local to the owned RX image.
constexpr uint32_t disable_mask = 1u << 10;
constexpr uint32_t disable_gpio_mux = 4u;
static inline bool disable_asserted() {
    return LPC_SGPIO->OUT_MUX_CFG[10] == disable_gpio_mux &&
           (LPC_SGPIO->GPIO_OENREG & disable_mask) != 0 &&
           (LPC_SGPIO->GPIO_OUTREG & disable_mask) != 0;
}
static inline bool prepare_disabled_gate() {
    // Set the latch high before selecting its physical output and enabling it.
    // All calls are serialized and only made after DMA inactivity is proven.
    LPC_SGPIO->GPIO_OUTREG |= disable_mask;
    LPC_SGPIO->OUT_MUX_CFG[10] = disable_gpio_mux;
    LPC_SGPIO->GPIO_OENREG |= disable_mask;
    asm volatile("dsb" ::: "memory");
    return disable_asserted();
}
static CaptureStatus gate_fault() {
    sgpio.streaming_disable();
    LPC_SGPIO->CTRL_ENABLE = 0;
    asm volatile("dsb" ::: "memory");
    ownership_fault = true;
    return CaptureStatus::OwnershipFault;
}

static inline bool dma_inactive() {
    return (LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number].CONFIG &
            enable_active_mask) == 0;
}

// IRQ may close the source only when the hardware already proves inactivity.
// No callback releases buffer ownership.
static void tc_handler() {
    if (dma_inactive()) sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    complete_irq = true;
}
static void err_handler() {
    if (dma_inactive()) sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    error_irq = true;
}

static CaptureStatus capture() {
    if (ownership_fault || !dma_inactive()) {
        ownership_fault = true;
        return CaptureStatus::OwnershipFault;
    }
    if (!initialized) {
        sgpio.init();
        initialized = true;
    }
    // Route and assert DISABLE before configure() enables any slice counters.
    if (!prepare_disabled_gate()) return gate_fault();
    // No artificial settling sleep. DISABLE readback/DSB remain mandatory.
    // The two bounded DMA polling sleeps below serve a different purpose.
    sgpio.configure(baseband::Direction::Receive);
    sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    if (!disable_asserted()) return gate_fault();

    // The source/destination bus masters, widths and increment settings mirror
    // the stock RX descriptor. Unlike the stock ring, LLI=0 ends the transfer.
    constexpr dma_hw::channel::Control control{
        1024, 0, 0, 2, 2, 0, 1, 0, 1, 0, 0, 0, 1
    };
    constexpr dma_hw::channel::Config config{
        0, 0, 0, dma_hw::FlowControl::PeripheralToMemory_DMAControl,
        1, 1, 0, 0, 0
    };
    const dma_hw::channel::LLI descriptor{
        reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
        reinterpret_cast<uint32_t>(samples), 0, control
    };

    chSysLock();
    complete_irq = false;
    error_irq = false;
    channel.configure(descriptor, config);
    channel.set_handlers(tc_handler, err_handler);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
    LPC_GPDMA->SYNC |= 1u;
#endif
    asm volatile("dmb" ::: "memory");
    channel.enable();
    sgpio.streaming_enable();
    chSysUnlock();

    // IRQ completion is latched, so an IRQ before the first poll is not lost.
    // No worker, indefinite wait, linked ring, or buffer reuse.
    const auto start = chTimeNow();
    while (!complete_irq && !error_irq && chTimeNow() - start < MS2ST(100))
        chThdSleepMilliseconds(1);

    chSysLock();
    // HALT first, retaining the SGPIO clock until the active DMA drains.
    auto& dma_config = LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number].CONFIG;
    if (dma_config & 1u) dma_config |= 1u << 18;
    asm volatile("dsb" ::: "memory");
    chSysUnlock();

    const auto stop = chTimeNow();
    while ((dma_config & (1u << 17)) && chTimeNow() - stop < MS2ST(20))
        chThdSleepMilliseconds(1);

    chSysLock();
    // Never clear E while A is set. On timeout quarantine the source and
    // retain the descriptor buffer and callbacks; no restart is permitted.
    if ((dma_config & enable_active_mask) == 1u) channel.disable();
    asm volatile("dsb" ::: "memory");
    sgpio.streaming_disable();
    LPC_SGPIO->CTRL_ENABLE = 0;
    asm volatile("dsb" ::: "memory");
    const bool failed = error_irq || (LPC_GPDMA->INTERRSTAT & channel_mask);
    const bool done = complete_irq;
    const bool quiet = dma_inactive() && LPC_SGPIO->CTRL_ENABLE == 0 && disable_asserted();
    if (quiet) {
        channel.set_handlers(nullptr, nullptr);
        channel.clear_interrupts();
    }
    asm volatile("dsb" ::: "memory");
    chSysUnlock();

    if (!quiet) {
        ownership_fault = true;
        return CaptureStatus::OwnershipFault;
    }
    if (failed) return CaptureStatus::DmaError;
    if (!done) return CaptureStatus::NoData;
    return CaptureStatus::Complete;
}
} // namespace neptun_rx
