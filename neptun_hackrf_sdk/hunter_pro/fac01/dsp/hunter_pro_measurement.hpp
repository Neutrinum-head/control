// SPDX-License-Identifier: GPL-2.0-or-later
// Independent host-qualified measurement model. No hardware or scheduler access.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>

#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro {
#else
namespace hunter_pro {
#endif
struct FrameSpec {
    int64_t center_hz;
    uint32_t fs_hz;
    uint32_t settings_id; // caller changes on gain, format, window or calibration change
    uint16_t first, end; // qualified fftshifted usable bin range [first,end)
};
inline bool same(const FrameSpec& a, const FrameSpec& b) {
    return a.center_hz==b.center_hz && a.fs_hz==b.fs_hz &&
           a.settings_id==b.settings_id && a.first==b.first && a.end==b.end;
}
// Fixed 20 MS/s / FFT2048 geometry; centre 10..7100 MHz, all bins.
// These helpers preserve the distinct rounded-event and truncated-board contracts.
inline int64_t fixed_peak_hz(int64_t center,unsigned peak){
    return center-10000000LL+int64_t((peak*78125u+4u)>>3);
}
inline int64_t fixed_peak_trunc_hz(int64_t center,unsigned peak){
    return center+(int32_t(peak)-1024)*78125/8;
}
// Input domain 0..7110000000 Hz; split at a multiple of 1000.
inline uint32_t rf_positive_khz(int64_t hz){
    // FAC-01 uses half-open integer kHz cells, including at the upper edge.
    return hz>=4000000000LL?4000000u+uint32_t(hz-4000000000LL)/1000u:uint32_t(hz)/1000u;
}
struct Event {
    uint64_t tick_us;
    int64_t frequency_hz;
    float level_dbfs;
    float background_dbfs;
    float excess_db;
    float width_hz; // 0 means unknown / unresolved, not zero physical bandwidth
    uint16_t peak_bin, first_bin, end_bin;
};
using EventSink=void (*)(void*,const Event&);
struct Result {
    size_t written=0, omitted=0;
    bool valid=false;
};
// Input: linear bin powers with identical FFT/window normalization on each frame.
// The baseline is explicitly measured under controlled reference conditions.
// No automatic RF acquisition, tuning, waveform classification or identification.
template<size_t N,bool FixedGeometry=false> class ReferenceWindow {
    static_assert(N>=2 && N<=2048 && (N&(N-1))==0,"FFT size");
    static_assert(!FixedGeometry||N==2048,"fixed geometry FFT");
public:
    bool configure(const FrameSpec& s) {
        if(!s.fs_hz || s.first>=s.end || s.end>N || s.center_hz<0 ||
           s.center_hz>INT64_MAX-int64_t(s.fs_hz)) return false;
        if constexpr(FixedGeometry){if(s.fs_hz!=20000000u||s.center_hz<10000000LL||s.center_hz>7100000000LL)return false;}
        // The array is value-initialized. add_reference is its only writer.
        // Skip the 8192-byte reset on a scalar-only retune.
        if(count_)reference_.fill(0);
        spec_=s; count_=0; ready_=false; configured_=true;
        return true;
    }
    bool add_reference(const FrameSpec& s, const std::array<float,N>& power) {
        if(!matches(s) || ready_ || count_==UINT32_MAX || !valid(power)) return false;
        const float w=1.0f/float(count_+1u);
        for(size_t k=s.first;k<s.end;++k) reference_[k]+=(power[k]-reference_[k])*w;
        ++count_; return true;
    }
    bool freeze(unsigned minimum=1) {
        if(!configured_ || !minimum || count_<minimum) return false;
        ready_=true; return true;
    }
    bool ready() const {return ready_;}
    uint32_t reference_count() const {return count_;}
    const std::array<float,N>& background_power() const {return reference_;}
    Result measure(const FrameSpec& s,const std::array<float,N>& power,
                   float threshold_db,uint64_t tick_us,Event* events,size_t capacity) const {
        Result r{};
        if(!matches(s)||!ready_||!valid(power)||!std::isfinite(threshold_db)||
           threshold_db<0||threshold_db>80||(!events&&capacity)) return r;
        return measure_ratio(s,power,std::pow(10.0f,threshold_db/10.0f),tick_us,events,capacity);
    }
    Result measure_ratio(const FrameSpec& s,const std::array<float,N>& power,
                         float ratio,uint64_t tick_us,Event* events,size_t capacity,EventSink sink=nullptr,void* ctx=nullptr) const {
        Result r{};
        if(!matches(s)||!ready_||!valid(power)||!std::isfinite(ratio)||ratio<1||(!events&&capacity))return r;
        return measure_impl(s,power,ratio,0.0f,tick_us,events,capacity,sink,ctx);
    }
    Result measure_floor(const FrameSpec& s,const std::array<float,N>& power,float ratio,float floor,uint64_t tick_us,Event* events,size_t capacity)const{
        if(!matches(s)||!valid(power)||!std::isfinite(ratio)||ratio<1||!std::isfinite(floor)||floor<=0||(!events&&capacity))return {};
        return measure_impl(s,power,ratio,floor,tick_us,events,capacity);
    }
    // Input already validated by the shared power conditioner.
    Result measure_conditioned_floor(const FrameSpec& s,const std::array<float,N>& power,float ratio,float floor,float peak,uint64_t tick_us,Event* events,size_t capacity,EventSink sink=nullptr,void* ctx=nullptr)const{
        if(!matches(s)||!std::isfinite(ratio)||ratio<1||!std::isfinite(floor)||floor<=0||(!events&&capacity))return {};
        if(peak<=floor*ratio){Result r{};r.valid=true;return r;}
        return measure_impl(s,power,ratio,floor,tick_us,events,capacity,sink,ctx);
    }
private:
    Result measure_impl(const FrameSpec& s,const std::array<float,N>& power,float ratio,float floor,uint64_t tick_us,Event* events,size_t capacity,EventSink sink=nullptr,void* ctx=nullptr)const{
        Result r{};
        const double df=FixedGeometry?9765.625:double(s.fs_hz)/double(N);
        const auto baseline=[&](size_t k){return floor>0?floor:reference_[k];};
        const float fixed_threshold=floor*ratio;
        const auto above=[&](size_t k){return power[k]>(floor>0?fixed_threshold:reference_[k]*ratio);};
        r.valid=true;
        float scalar_db=0;bool scalar_db_valid=false;
        for(size_t k=s.first;k<s.end;) {
            if(!above(k)){++k;continue;}
            const size_t begin=k; size_t peak=k;
            do { if(power[k]>power[peak])peak=k; ++k; } while(k<s.end&&above(k));
            if(!sink&&r.written==capacity){++r.omitted;continue;}
            Event e{};
            e.tick_us=tick_us;
            if constexpr(FixedGeometry)e.frequency_hz=fixed_peak_hz(s.center_hz,unsigned(peak));
            else e.frequency_hz=static_cast<int64_t>(std::llround(double(s.center_hz)+(double(peak)-double(N)/2.0)*df));
            e.level_dbfs=10.0f*std::log10(power[peak]);
            if(floor>0){
                if(!scalar_db_valid){scalar_db=10.0f*std::log10(floor);scalar_db_valid=true;}
                e.background_dbfs=scalar_db;
            }else e.background_dbfs=10.0f*std::log10(baseline(peak));
            e.excess_db=e.level_dbfs-e.background_dbfs;
            e.peak_bin=uint16_t(peak);e.first_bin=uint16_t(begin);e.end_bin=uint16_t(k);
            // Unresolved and edge-truncated lobes have no qualified -3 dB width.
            const float half=0.5f*power[peak];
            size_t left=peak,right=peak;
            while(left>s.first && power[left-1]>=half)--left;
            while(right+1<s.end && power[right+1]>=half)++right;
            if(left>s.first && right+1<s.end && right>left) {
                const double a=power[left-1], b=power[left];
                const double c=power[right], d=power[right+1];
                if(b>a && c>d) {
                    const double l=double(left-1)+(half-a)/(b-a);
                    const double h=double(right)+(c-half)/(c-d);
                    e.width_hz=float((h-l)*df);
                }
            }
            if(sink)sink(ctx,e);else events[r.written]=e;
            ++r.written;
        }
        return r;
    }
private:
    bool matches(const FrameSpec& s) const {return configured_&&same(spec_,s);}
    bool valid(const std::array<float,N>& p) const {
        for(size_t k=spec_.first;k<spec_.end;++k)
            if(!std::isfinite(p[k])||p[k]<=0) return false;
        return true;
    }
    FrameSpec spec_{};
    std::array<float,N> reference_{};
    uint32_t count_=0;
    bool configured_=false,ready_=false;
};
} // namespace hunter_pro
