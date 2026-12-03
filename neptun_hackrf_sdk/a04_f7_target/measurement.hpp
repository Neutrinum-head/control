// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_measure {
constexpr unsigned count=128;
struct Stats { unsigned peak,maximum,left,right,median; };
inline bool analyze(const uint8_t (&bars)[count],Stats& s,const neptun_config::Channel& cfg){
    uint8_t hist[81]{};
    s.peak=0;s.maximum=0;s.left=0;s.right=0;s.median=0;
    unsigned used=0;
    for(unsigned i=0;i<count;++i){
        if(!neptun_config::included(cfg,i))continue;
        ++used;
        const unsigned v=bars[i];
        if(v>80)return false;
        ++hist[v];
        if(v>s.maximum){s.maximum=v;s.peak=i;}
        if(i<64){if(v>s.left)s.left=v;}
        else if(v>s.right)s.right=v;
    }
    if(!used)return false;
    unsigned total=0;
    for(unsigned i=0;i<=80;++i){
        total+=hist[i];
        if(total>=(used+1u)/2u){s.median=i;break;}
    }
    return true;
}
inline void level(char* dst,unsigned v){
    const unsigned magnitude=80u-v;
    dst[0]=(v==0||v==80)?'~':' ';
    dst[1]=magnitude?'-':' ';
    dst[2]=magnitude>=10?char('0'+magnitude/10u):' ';
    dst[3]=char('0'+magnitude%10u);
}
inline void format_peak(const Stats& s,char (&line)[20],const neptun_config::Channel& cfg){
    const unsigned f=neptun_config::peak_tenth_mhz(cfg,s.peak);
    line[4]=char('0'+f/10000u);
    line[5]=char('0'+f/1000u%10u);
    line[6]=char('0'+f/100u%10u);
    line[7]=char('0'+f/10u%10u);
    if(line[4]=='0'){line[4]=' ';if(line[5]=='0'){line[5]=' ';if(line[6]=='0')line[6]=' ';}}
    line[9]=char('0'+f%10u);
    level(line+11,s.maximum);
}
inline void format_mhz(char* p,uint32_t khz){
    for(int i=7;i>=0;--i){
        if(i==4){p[i]='.';continue;}
        p[i]=char('0'+khz%10u);khz/=10u;
    }
    for(unsigned i=0;i<3&&p[i]=='0';++i)p[i]=' ';
}
inline void format_full_peak(uint32_t khz,uint8_t db,char (&line)[21]){
    format_mhz(line+3,khz);
    level(line+12,db);
}
inline void format_range(char (&line)[20],const neptun_config::Channel& cfg){
    format_mhz(line,cfg.start_khz);format_mhz(line+10,cfg.stop_khz);
}
inline void format_summary(const Stats& s,char (&line)[23]){
    level(line+1,s.median);level(line+7,s.left);level(line+13,s.right);
    if(s.left==0||s.left==80||s.right==0||s.right==80){line[19]='-';line[20]='-';line[21]='-';return;}
    const int delta=int(s.right)-int(s.left);
    const unsigned mag=static_cast<unsigned>(delta<0?-delta:delta);
    line[19]=delta<0?'-':'+';
    line[20]=char('0'+mag/10u);line[21]=char('0'+mag%10u);
}
inline void format_halves(const Stats& s,char (&line)[19]){
    level(line+1,s.left);level(line+7,s.right);
    if(s.left==0||s.left==80||s.right==0||s.right==80){
        line[13]='-';line[14]='-';line[15]='-';return;
    }
    const int delta=int(s.right)-int(s.left);
    const unsigned mag=static_cast<unsigned>(delta<0?-delta:delta);
    line[13]=delta<0?'-':'+';
    line[14]=char('0'+mag/10u);line[15]=char('0'+mag%10u);
}
}
