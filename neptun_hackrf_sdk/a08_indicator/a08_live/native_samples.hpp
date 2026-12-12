// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Typed adapter for immutable, completed C8 laboratory sample blocks.
// No aliasing, extra sample array, capture scheduling, or hardware access.
#include "../a08_3/block_moments.hpp"
#include <type_traits>
#include <utility>
namespace neptun_indicator::native_input {
namespace bm=neptun_indicator::bounded;
template<bm::Path path,class Sample>
bool collect_native(const Sample* samples,size_t count,bm::Block& out) {
    static_assert(sizeof(Sample)==2,"C8 sample extent");
    static_assert(std::is_same<decltype(std::declval<const Sample&>().real()),int8_t>::value,"signed C8 I");
    static_assert(std::is_same<decltype(std::declval<const Sample&>().imag()),int8_t>::value,"signed C8 Q");
    if(!samples)return false;
    return bm::collect_read<path>([samples](size_t i){
        const auto& s=samples[i];return IQ8{s.real(),s.imag()};
    },count,out);
}
}
