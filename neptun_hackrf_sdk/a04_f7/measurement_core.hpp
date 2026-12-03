// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstddef>

namespace neptun_measure_core {
// Host-qualified candidate math, not yet ARM resource/placement qualified.
using Complex=std::complex<float>;
constexpr double pi=3.1415926535897932384626433832795;
constexpr unsigned max_fft=2048;
enum class Window:uint8_t { Rect=0,Hann=1,FlatTop=2 };

inline bool valid_size(unsigned n){
    return n>=256&&n<=max_fft&&(n&(n-1))==0;
}
inline bool valid_window(Window w){
    return w==Window::Rect||w==Window::Hann||w==Window::FlatTop;
}
inline double weight(Window w,unsigned i,unsigned n){
    if(w==Window::Rect)return 1.0;
    const double x=2*pi*i/n;
    if(w==Window::Hann)return 0.5-0.5*std::cos(x);
    // Standard five-term periodic flat-top, normalized later by sum(w).
    return 0.21557895-0.41663158*std::cos(x)+0.277263158*std::cos(2*x)
           -0.083578947*std::cos(3*x)+0.006947368*std::cos(4*x);
}
struct WindowInfo { double sum,square_sum,enbw_hz; };
inline bool window_info(unsigned n,uint32_t fs,Window w,WindowInfo& r){
    if(!valid_size(n)||!fs||!valid_window(w))return false;
    r.sum=0;r.square_sum=0;
    for(unsigned i=0;i<n;++i){const double v=weight(w,i,n);r.sum+=v;r.square_sum+=v*v;}
    r.enbw_hz=double(fs)*r.square_sum/(r.sum*r.sum);
    return true;
}
// Natural-order input and output, forward transform.
inline bool fft(Complex* x,unsigned n){
    if(!x||!valid_size(n))return false;
    for(unsigned i=1,j=0;i<n;++i){
        unsigned bit=n>>1;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;
        if(i<j){const auto t=x[i];x[i]=x[j];x[j]=t;}
    }
    for(unsigned len=2;len<=n;len<<=1){
        const double a=-2*pi/len;
        const Complex root(float(std::cos(a)),float(std::sin(a)));
        for(unsigned i=0;i<n;i+=len){
            Complex phase(1,0);
            for(unsigned j=0;j<len/2;++j){
                const auto u=x[i+j],v=x[i+j+len/2]*phase;
                x[i+j]=u+v;x[i+j+len/2]=u-v;phase*=root;
            }
        }
    }
    return true;
}
// Input and work must be distinct. Caller owns all storage, no allocation.
// Power is fftshifted and normalized to unit coherent complex amplitude.
inline bool measure(const Complex* input,Complex* work,float* power,
                    unsigned n,uint32_t fs,Window w){
    WindowInfo info{};
    if(!input||!work||!power||input==work||!window_info(n,fs,w,info))return false;
    for(unsigned i=0;i<n;++i)work[i]=input[i]*float(weight(w,i,n));
    if(!fft(work,n))return false;
    const float scale=float(1.0/info.sum);
    for(unsigned k=0;k<n;++k){
        const auto v=work[(k+n/2)%n]*scale;
        power[k]=std::norm(v);
    }
    return true;
}
// Frequency is the actual bin center, not the midpoint of a max-pair bar.
inline double bin_hz(int64_t center,uint32_t fs,unsigned n,unsigned k){
    return double(center)+double(int(k)-int(n/2))*double(fs)/n;
}
struct Peak { unsigned bin;double hz,dbfs;bool interpolated; };
inline bool peak(const float* power,unsigned n,uint32_t fs,int64_t center,
                 Window w,Peak& out){
    if(!power||!valid_size(n)||!fs||!valid_window(w))return false;
    unsigned k=0;
    for(unsigned i=0;i<n;++i){
        if(!std::isfinite(power[i])||power[i]<0)return false;
        if(power[i]>power[k])k=i;
    }
    if(!(power[k]>0))return false;
    double d=0,y=10*std::log10(double(power[k]));
    bool refined=false;
    // Log-parabolic interpolation is an estimate for a resolved isolated tone.
    // Flat-top is intentionally not used for this estimator.
    if(w==Window::Hann&&k>0&&k+1<n&&power[k-1]>0&&power[k+1]>0){
        const double a=10*std::log10(double(power[k-1]));
        const double c=10*std::log10(double(power[k+1]));
        const double q=a-2*y+c;
        if(q<0){
            const double trial=0.5*(a-c)/q;
            if(std::abs(trial)<=0.5){d=trial;refined=true;}
        }
    }
    out.bin=k;out.hz=bin_hz(center,fs,n,k)+d*double(fs)/n;
    out.dbfs=y;out.interpolated=refined;
    return true;
}
struct Settings { uint32_t fs;unsigned n;Window window;uint8_t lna,vga,amp; };
inline bool same(const Settings& a,const Settings& b){
    return a.fs==b.fs&&a.n==b.n&&a.window==b.window&&
        a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp;
}
struct CalibrationPoint {
    int64_t hz;
    double correction_db, min_dbfs,max_dbfs;
};
inline bool valid_point(const CalibrationPoint& p){
    return p.hz>=0&&p.hz<=7100000000LL&&
        std::isfinite(p.correction_db)&&std::isfinite(p.min_dbfs)&&
        std::isfinite(p.max_dbfs)&&p.min_dbfs<=p.max_dbfs&&p.max_dbfs<=0;
}
// Table points are measured, sorted, tied to exact acquisition settings.
// Refuse extrapolation, mismatched settings, and unqualified amplitude range.
inline bool calibrated_dbm(const Settings& measured,const Settings& table,
    const CalibrationPoint* p,unsigned count,int64_t hz,double dbfs,double& dbm){
    if(!p||!count||!same(measured,table)||!std::isfinite(dbfs))return false;
    for(unsigned i=0;i<count;++i){
        if(!valid_point(p[i])||(i&&p[i].hz<=p[i-1].hz))return false;
    }
    if(hz<p[0].hz||hz>p[count-1].hz)return false;
    for(unsigned i=0;i<count;++i){
        const auto& a=p[i];
        if(hz==a.hz){
            if(dbfs<a.min_dbfs||dbfs>a.max_dbfs)return false;
            dbm=dbfs+a.correction_db;return std::isfinite(dbm);
        }
        if(hz<a.hz&&i){
            const auto& l=p[i-1];
            if(dbfs<a.min_dbfs||dbfs>a.max_dbfs||dbfs<l.min_dbfs||dbfs>l.max_dbfs)return false;
            const double t=double(hz-l.hz)/double(a.hz-l.hz);
            dbm=dbfs+l.correction_db+t*(a.correction_db-l.correction_db);
            return std::isfinite(dbm);
        }
    }
    return false;
}
// Pure half-open interval partition. Width is caller-supplied qualified usable
// coverage, not sample rate. This does not tune or acquire RF.
struct Range { int64_t low,high;uint32_t usable_hz; };
struct Segment { int64_t low,high,center; };
inline bool valid(const Range& r){
    return r.low>=0&&r.high>r.low&&r.high<=7100000000LL&&
        r.usable_hz>0&&r.usable_hz<=20000000u;
}
inline uint64_t segment_count(const Range& r){
    if(!valid(r))return 0;
    const uint64_t span=uint64_t(r.high-r.low);
    return (span+r.usable_hz-1)/r.usable_hz;
}
inline bool segment(const Range& r,uint64_t i,Segment& s){
    const auto n=segment_count(r);
    if(i>=n)return false;
    s.low=r.low+int64_t(i*r.usable_hz);
    const auto high=s.low+r.usable_hz;
    s.high=high<r.high?high:r.high;
    s.center=s.low+(s.high-s.low)/2;
    return true;
}
// A spectrum segment is usable only if the acquisition reports a verified
// coverage interval containing the entire requested half-open segment.
inline bool covers(const Segment& s,int64_t actual_low,int64_t actual_high){
    return s.high>s.low&&actual_low<=s.low&&actual_high>=s.high;
}
}
