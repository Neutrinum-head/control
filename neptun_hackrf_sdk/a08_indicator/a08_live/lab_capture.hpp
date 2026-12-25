// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Native Mayhem M4 bridge for cable-fed laboratory generator tests ONLY.
// Include from the sole owned processor TU, after existing lifecycle gate.
// No new DMA/SGPIO driver, no tuning, no IPC, no synthetic fallback.
// Source candidate: native target compile and full integration still required.
#include "../../a04_f6_f2/rx_m4_adapter.hpp"
#include "native_samples.hpp"
namespace neptun_indicator::lab_capture {
namespace bm=neptun_indicator::bounded;
enum class Status:uint8_t { Complete, NotAuthorized, NoData, DmaError, OwnershipFault, Invalid };
template<bm::Path path>
Status acquire(bool owned_and_authorized,bm::Block& out) {
    out={};
    if(!owned_and_authorized)return Status::NotAuthorized;
    const auto result=neptun_rx::capture();
    if(result==neptun_rx::CaptureStatus::NoData)return Status::NoData;
    if(result==neptun_rx::CaptureStatus::DmaError)return Status::DmaError;
    if(result!=neptun_rx::CaptureStatus::Complete)return Status::OwnershipFault;
    // The qualified capture returns Complete only after stream/DMA quiescence
    // and handler retirement. Read that exact buffer without another copy.
    if(!native_input::collect_native<path>(neptun_rx::samples,neptun_rx::capture_samples,out)){
        out={};return Status::Invalid;
    }
    return Status::Complete;
}
}
