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
// The midpoint of the two FFT bins in a bar, rounded to 0.1 MHz.
// Nominal center 99 MHz, Fs=20 MS/s, N=256. Not a calibrated frequency.
constexpr unsigned nominal_tenth_mhz(unsigned i){
    return (89000000u+156250u*i+39062u+50000u)/100000u;
}
inline void level(char* dst,unsigned v){
    const unsigned magnitude=80u-v;
    dst[0]=(v==0||v==80)?'~':' ';
    dst[1]=magnitude?'-':' ';
    dst[2]=magnitude>=10?char('0'+magnitude/10u):' ';
    dst[3]=char('0'+magnitude%10u);
}
inline void format_peak(const Stats& s,char (&line)[20],const neptun_config::Channel& cfg){
    const unsigned f=(neptun_config::bar_hz(cfg,s.peak)+50000u)/100000u;
    line[4]=char('0'+f/1000u);
    if(line[4]=='0')line[4]=' ';
    line[5]=char('0'+(f/100u)%10u);
    line[6]=char('0'+(f/10u)%10u);
    line[8]=char('0'+f%10u);
    level(line+11,s.maximum);
}
inline void format_median(const Stats& s,char (&line)[18],const neptun_config::Channel& cfg){
    line[0]=char('0'+cfg.start_mhz/100u);if(line[0]=='0')line[0]=' ';
    line[1]=char('0'+cfg.start_mhz/10u%10u);line[2]=char('0'+cfg.start_mhz%10u);
    line[5]=char('0'+cfg.stop_mhz/100u);if(line[5]=='0')line[5]=' ';
    line[6]=char('0'+cfg.stop_mhz/10u%10u);line[7]=char('0'+cfg.stop_mhz%10u);
    level(line+13,s.median);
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
