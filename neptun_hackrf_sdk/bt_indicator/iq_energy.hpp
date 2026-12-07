#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun { namespace bt {
struct IQ8 { int8_t i; int8_t q; };
static_assert(sizeof(IQ8)==2, "IQ8 layout");
enum class Quality : uint8_t { incomplete, valid, clipped, invalid };
struct Measurement {
    uint64_t sum;
    uint32_t count;
    uint32_t peak;
    uint32_t rail_count;
    Quality quality;
};
class EnergyWindow {
    uint64_t sum_=0;
    uint32_t n_=0, peak_=0, rail_=0, target_=0;
    bool invalid_=true;
public:
    bool begin(uint32_t count) noexcept {
        sum_=0; n_=0; peak_=0; rail_=0;
        target_=count; invalid_=count==0;
        return !invalid_;
    }
    void gap() noexcept { invalid_=true; }
    bool append(const IQ8* data, size_t count) noexcept {
        if (invalid_ || count>target_-n_ || (!data && count!=0)) {
            invalid_=true;
            return false;
        }
        for (size_t k=0;k<count;++k) {
            const int32_t i=data[k].i, q=data[k].q;
            const uint32_t p=static_cast<uint32_t>(i*i+q*q);
            sum_+=p;
            if (p>peak_) peak_=p;
            if (i==-128 || i==127 || q==-128 || q==127) ++rail_;
        }
        n_+=static_cast<uint32_t>(count);
        return true;
    }
    Measurement read() const noexcept {
        const Quality quality=invalid_ ? Quality::invalid :
            (n_!=target_ ? Quality::incomplete :
             (rail_ ? Quality::clipped : Quality::valid));
        return Measurement{sum_,n_,peak_,rail_,quality};
    }
};
}} // namespace neptun::bt
