// SPDX-License-Identifier: GPL-2.0-or-later
// Compile-only isolated wrapper around unchanged A08.3A host candidate.
// No hardware, RF, allocation, or Mayhem API.
#include "../a08_3/block_moments.hpp"
#ifndef A08_PROBE_FLOAT
#error select exactly one candidate
#endif
static_assert(A08_PROBE_FLOAT==0 || A08_PROBE_FLOAT==1,"candidate");
namespace ni=neptun_indicator;
namespace bm=neptun_indicator::bounded;
bool probe_collect(const ni::IQ8* samples, std::size_t n, bm::Block& out) {
    constexpr auto path=A08_PROBE_FLOAT ? bm::Path::FloatCorrected : bm::Path::Integer;
    return bm::collect<path>(samples,n,out);
}
