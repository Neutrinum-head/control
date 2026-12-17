// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::civil_clock {
#else
namespace neptun::civil_clock {
#endif
// Civil seconds in the NHJ RTC domain, not Unix time. Zero means unknown.
using Key=uint32_t;
constexpr Key limit=2524608000u;
struct Stamp {uint32_t date=0,time=0;};
constexpr unsigned month_days(unsigned m,bool leap){return m==2?28u+leap:30u+((m+(m>=8))&1u);}
constexpr bool valid(uint32_t date,uint32_t time){
    const unsigned y=date/10000u,m=date/100u%100u,d=date%100u;
    return y>=2020&&y<=2099&&m>=1&&m<=12&&d>=1&&d<=month_days(m,y%4u==0)&&time/10000u<24&&time/100u%100u<60&&time%100u<60;
}
// Caller has already validated the source date/time.
inline Key encode_valid(uint32_t date,uint32_t time){
    const unsigned y=date/10000u-2020u,m=date/100u%100u,d=date%100u;
    const unsigned days=y*365u+(y+3u)/4u+(m<=2?(m-1u)*31u:59u+(y%4u==0)+(153u*(m-3u)+2u)/5u)+d-1u;
    return days*86400u+(time/10000u)*3600u+(time/100u%100u)*60u+time%100u+1u;
}
inline Key encode(uint32_t date,uint32_t time){return valid(date,time)?encode_valid(date,time):0;}
constexpr Key add(Key key,uint32_t sec){return key&&key<=limit&&sec<=limit-key?key+sec:0;}
inline uint32_t tod(Key key){return (key-1u)%86400u;}
inline Stamp decode(Key key){
    if(!key||key>limit)return {};
    unsigned day=(key-1u)/86400u,t=tod(key),y=2020u+4u*(day/1461u);day%=1461u;
    if(day>=366u){day-=366u;y+=1u+day/365u;day%=365u;}
    unsigned m=1;for(;;++m){const unsigned n=month_days(m,y%4u==0);if(day<n)break;day-=n;}
    return {y*10000u+m*100u+day+1u,t/3600u*10000u+t/60u%60u*100u+t%60u};
}
}
