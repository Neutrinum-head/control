// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifndef F10E_MATH_ATTR

#if defined(NEPTUN_F10E_IPA_MATH)
#define F10E_MATH_ATTR __attribute__((noinline,noclone))
#else
#define F10E_MATH_ATTR __attribute__((noipa))
#endif
#endif
namespace neptun_a05 {
// Compact exact grouped frequency difference, e.g. -1G234M567k890Hz.
// Line::s64 already implements bounded decimal conversion without div64.
template<class Line>
inline void grouped_delta(Line& out,int64_t hz){
    Line digits;digits.s64(hz);
    unsigned i=hz<0?1u:0u;
    if(i)out.ch('-');
    for(;i<digits.len;++i){
        out.ch(digits.data[i]);
        const unsigned left=digits.len-i-1;
        if(left==9)out.ch('G');
        else if(left==6)out.ch('M');
        else if(left==3)out.ch('k');
    }
    out.str("Hz");
}
inline bool setup_numeric(unsigned id){return id==6||id==10||id==12||id==13||id==19;}
inline int64_t setup_value(const neptun_config::Channel& c,const neptun_cal::Reference& r,const Markers& m,unsigned id){
    if(id==12)return neptun_mk::khz_hz(r.khz);
    return int64_t(id==6?c.average:id==10?int(neptun_config::fft_size(c)):id==13?-int(r.input_dbm):-int(m.level))*1000000;
}
// Negative-only levels use an explicitly labelled positive magnitude keypad.
// Validate a candidate atomically; the caller invalidates old RF captures.
template<bool LocalCal=true>
F10E_MATH_ATTR inline bool edit_setup_value(neptun_config::Channel& c,neptun_cal::Reference& r,Markers& m,unsigned id,int d,bool select,int64_t n){
    if(id>=field_count||quick_field(id)||id==14||(!LocalCal&&id>=11&&id<=13))return false;
    auto nc=c;auto nr=r;auto nm=m;
    if(n>=0){
        if(!setup_numeric(id))return false;
        if(LocalCal&&id==12){
            if(apply_number(nc,nr.khz,nm,id,n)!=NumberResult::Ok)return false;
        }else{
            if(n>2048000000LL)return false;
            unsigned v=0;
            if(!neptun_mk::exact_million(n,v))return false;
            if(id==6){if(v>8)return false;nc.average=uint8_t(v);}
            else if(id==10){if(v!=256&&v!=512&&v!=1024&&v!=2048)return false;
                nc.fft_shift=v==256?0:v==512?1:v==1024?2:3;
                if(nc.average>8)nc.average=8;
            }else if(LocalCal&&id==13){if(v<20||v>120)return false;nr.input_dbm=-int(v);}
            else {if(v>80)return false;nm.level=-int(v);}
        }
    }else{
        if(select)d=1;
        if(!d)return false;
        if(d>32)d=32;
        if(d< -32)d=-32;
        const int sign=d>0?1:-1;
        for(unsigned i=0;i<unsigned(d>0?d:-d);++i){
            if(LocalCal&&id==11)nr.enabled=!nr.enabled;
            else if(LocalCal&&id==12)nr.khz=neptun_config::adjust(nr.khz,sign,nc.step_khz,0,neptun_config::max_khz);
            else if(LocalCal&&id==13){int v=nr.input_dbm+sign;if(v>=-120&&v<=-20)nr.input_dbm=v;}
            else if(marker_bit(id))nm.mode^=uint8_t(marker_bit(id));
            else if(id==19){int v=nm.level+sign;if(v>=-80&&v<=0)nm.level=v;}
            else neptun_config::edit_draft(nc,id,sign);
            if(!settings_valid(nc,nr,nm))return false;
        }
    }
    if(!settings_valid(nc,nr,nm))return false;
    keep_markers_visible(nc,nm);
    c=nc;r=nr;m=nm;return true;
}
}
