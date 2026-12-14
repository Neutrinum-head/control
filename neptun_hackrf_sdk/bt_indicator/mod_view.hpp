// SPDX-License-Identifier: GPL-2.0-or-later
// Generic RF laboratory diagnostic: aggregate occupancy only, no symbols or IDs.
#pragma once
#include <cstdint>
namespace neptun_mod {
constexpr unsigned side=32, cells=1024, slots=22;
// Display-only clocks; spans <= 30000 ticks at the pinned 1 kHz clock.
inline unsigned fade_units(uint32_t elapsed,uint32_t span,uint32_t& remainder){
    if(!span){remainder=0;return 0;}
    if(elapsed>=span){remainder=0;return 255;}
    const uint32_t scaled=elapsed*255u+remainder;
    remainder=scaled%span;return scaled/span;
}
inline bool context_allowed(bool active,unsigned old_context,unsigned next_context,
                            uint32_t age,uint32_t span,bool frozen){
    return !frozen&&(!active||old_context==next_context||(span&&age>=span));
}
inline uint8_t phosphor_level(uint8_t intensity){
    return intensity?uint8_t(1u+(unsigned(intensity)-1u)/32u):0;
}
inline bool held(uint32_t now,uint32_t event,uint32_t duration){
    return duration&&uint32_t(now-event)<duration;
}
inline void bump(uint32_t& n){if(n<999999u)++n;}
struct View {
    uint16_t iq[slots],phase[slots];
    uint16_t cv2,kurt,r1sq,count;
    uint16_t rails=0;uint8_t zoom=0;
};
inline unsigned choose_zoom(unsigned mode,unsigned peak){
    if(mode!=1u)return mode>=2u&&mode<=4u?mode-1u:0u;
    unsigned z=0;if(peak)while(z<3u&&peak<=(90u>>(z+1u)))++z;
    return z;
}
inline unsigned energy_weight(uint32_t p){
    return p>=419430u?4u:p>=41943u?3u:p>=4194u?2u:1u;
}
inline unsigned rail_percent100(unsigned r,unsigned total){
    return total&&r<=total?(r*10000u+total/2u)/total:0u;
}
struct Settings{uint8_t mode=0,lna=24,vga=20,rate=0,ph=3,msg=3,scale=1;};
inline bool settings_valid(const Settings& s){
    return s.mode<5&&s.lna<=40&&s.lna%8==0&&s.vga<=62&&s.vga%2==0&&s.rate<2&&s.ph<8&&s.msg<6&&s.scale<5;
}
constexpr unsigned settings_bytes=24;
inline uint32_t get_setting32(const uint8_t* p){
    uint32_t v=0;for(unsigned k=0;k<4;++k)v|=uint32_t(p[k])<<(8u*k);return v;
}
inline void put_setting32(uint8_t* p,uint32_t v){for(unsigned k=0;k<4;++k)p[k]=uint8_t(v>>(8u*k));}
inline uint32_t setting_hash(const uint8_t* p){
    uint32_t h=2166136261u;for(unsigned k=0;k<20;++k)h=(h^p[k])*16777619u;return h;
}
inline bool encode_settings(uint8_t* p,uint32_t gen,const Settings& s){
    if(!gen||!settings_valid(s))return false;
    for(unsigned k=0;k<settings_bytes;++k)p[k]=0;
    p[0]='N';p[1]='B';p[2]='1';p[3]=1;put_setting32(p+4,gen);
    p[8]=s.mode;p[9]=s.lna;p[10]=s.vga;p[11]=s.rate;p[12]=s.ph;p[13]=s.msg;p[14]=s.scale;
    put_setting32(p+20,setting_hash(p));return true;
}
inline bool decode_settings(const uint8_t* p,uint32_t& gen,Settings& s){
    const uint32_t g=get_setting32(p+4);
    if(p[0]!='N'||p[1]!='B'||p[2]!='1'||p[3]!=1||!g||get_setting32(p+20)!=setting_hash(p))return false;
    for(unsigned k=15;k<20;++k)if(p[k])return false;
    const Settings t{p[8],p[9],p[10],p[11],p[12],p[13],p[14]};
    if(!settings_valid(t))return false;
    gen=g;s=t;return true;
}
inline bool newer_settings(uint32_t a,uint32_t b){return a!=b&&uint32_t(a-b)<0x80000000u;}
inline void mark(uint8_t* bins,unsigned x,unsigned y){
    auto& c=bins[y*side+x];if(c<63u)++c;
}
// Bounded sparse representation: 22 highest saturated counts, ties distributed.
inline void compact(const uint8_t* bins,uint16_t* out){
    uint16_t counts[64]{};
    for(unsigned k=0;k<cells;++k)++counts[bins[k]];
    unsigned threshold=63,above=0;
    while(threshold>1u&&above+counts[threshold]<slots){above+=counts[threshold];--threshold;}
    const unsigned ties=counts[threshold],budget=slots-above;
    unsigned used=0,acc=0;
    for(unsigned k=0;k<cells;++k){
        const unsigned c=bins[k];
        if(c>threshold)out[used++]=uint16_t((c<<10)|k);
        else if(c==threshold&&ties){
            acc+=budget;if(acc>=ties){acc-=ties;out[used++]=uint16_t((c<<10)|k);}
        }
    }
    while(used<slots)out[used++]=0;
}
inline unsigned phase_bin(int32_t re,int32_t im){
    const unsigned a=unsigned(re<0?-re:re),b=unsigned(im<0?-im:im);
    const unsigned q=a+b?8u*b/(a+b):0;
    const int v=re>=0?int(q):16-int(q);
    const int x=16+(im<0?-v:v);
    return unsigned(x>31?31:x);
}
inline uint16_t percent(float x,unsigned cap){
    if(!(x>0.0f))return 0;
    if(x>=float(cap)/100.0f)return uint16_t(cap);
    return uint16_t(x*100.0f+0.5f);
}
struct Accumulator {
    uint8_t iq_bins[cells]{},phase_bins[cells]{};
    uint32_t count=0,sum_p=0,sum_a=0,pair_p=0,prev_p=0;
    uint64_t sum_p2=0;
    int32_t re_sum=0,im_sum=0,pi=0,pq=0;
    unsigned zoom=0;
    void reset(){
        for(unsigned k=0;k<cells;++k){iq_bins[k]=0;phase_bins[k]=0;}
        count=sum_p=sum_a=pair_p=prev_p=0;sum_p2=0;re_sum=im_sum=pi=pq=0;zoom=0;
    }
    void push(int32_t i,int32_t q,uint32_t p,uint32_t env_q4){
        // Bounded by the caller's 2048 signed C8 raw samples.
        ++count;sum_p+=p;sum_a+=env_q4;sum_p2+=uint64_t(p)*p;
        if(p){
            const int32_t factor=int32_t(1u<<zoom),di=i*factor,dq=q*factor;
            if(di>=-128&&di<=127&&dq>=-128&&dq<=127)
                mark(iq_bins,unsigned(di+128)/8u,unsigned(dq+128)/8u);
            if(prev_p){
                const int32_t re=pi*i+pq*q,im=pi*q-pq*i;
                const unsigned y=(env_q4<<zoom)/91u;
                if(y<32u)mark(phase_bins,phase_bin(re,im),y);
                re_sum+=re;im_sum+=im;pair_p+=prev_p+p;
            }
        }
        pi=i;pq=q;prev_p=p;
    }
    void finish(View& v)const{
        v={};v.zoom=uint8_t(zoom);
        if(count!=2048u||!sum_p||!sum_a)return;
        compact(iq_bins,v.iq);compact(phase_bins,v.phase);v.count=uint16_t(count);
        const float p=float(sum_p)/float(count);
        const float a=float(sum_a)/(16.0f*float(count));
        v.cv2=percent(p/(a*a)-1.0f,999);
        v.kurt=percent((float(sum_p2)/float(count))/(p*p),999);
        if(pair_p){
            const float re=2.0f*float(re_sum)/float(pair_p);
            const float im=2.0f*float(im_sum)/float(pair_p);
            v.r1sq=percent(re*re+im*im,100);
        }
    }
};
inline bool valid(const View& v){
    if(v.zoom>3u||v.rails>2048u||(v.rails&&v.count))return false;
    if(v.count!=2048u&&(v.count||v.cv2||v.kurt||v.r1sq))return false;
    if(v.cv2>999||v.kurt>999||v.r1sq>100)return false;
    for(unsigned panel=0;panel<2;++panel){
        const auto* a=panel?v.phase:v.iq;bool ended=false;
        for(unsigned k=0;k<slots;++k){
            const unsigned x=a[k];if(!x){ended=true;continue;}
            if(ended||!v.count||!(x>>10))return false;
            for(unsigned j=0;j<k;++j)if((a[j]&1023u)==(x&1023u))return false;
        }
    }
    return true;
}
} // namespace neptun_mod
