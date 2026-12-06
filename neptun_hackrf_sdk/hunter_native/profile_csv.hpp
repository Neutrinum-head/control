// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "lab_features.hpp"
namespace hunter_bench {
struct Profile { uint32_t start_khz,stop_khz; uint8_t lna,vga,threshold; };
constexpr unsigned profile_bytes=24;
inline bool valid(Profile p){
    return p.start_khz<p.stop_khz&&p.stop_khz<=7100000u&&
           p.lna<=40&&p.lna%8==0&&p.vga<=62&&p.vga%2==0&&
           p.threshold>0&&p.threshold<80;
}
inline void put32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(i*8));}
inline uint32_t get32(const uint8_t* p){
    uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8*i);return v;
}
inline uint32_t hash(const uint8_t* p,unsigned n){
    uint32_t v=2166136261u;for(unsigned i=0;i<n;++i)v=(v^p[i])*16777619u;return v;
}
inline bool encode(Profile p,uint8_t* out,size_t n){
    if(!out||n!=profile_bytes||!valid(p))return false;
    for(unsigned i=0;i<n;++i)out[i]=0;
    out[0]='N';out[1]='H';out[2]='P';out[3]=1;
    put32(out+4,p.start_khz);put32(out+8,p.stop_khz);
    out[12]=p.lna;out[13]=p.vga;out[14]=p.threshold;
    put32(out+20,hash(out,20));return true;
}
inline bool decode(const uint8_t* in,size_t n,Profile& out){
    if(!in||n!=profile_bytes||in[0]!='N'||in[1]!='H'||in[2]!='P'||in[3]!=1||
       get32(in+20)!=hash(in,20))return false;
    for(unsigned i=15;i<20;++i)if(in[i])return false;
    const Profile p{get32(in+4),get32(in+8),in[12],in[13],in[14]};
    if(!valid(p))return false;
    out=p;return true;
}
// Bounded decimal writer, no printf or heap.
class Line {
public:
    Line(char* data,size_t capacity):data_(data),capacity_(capacity){}
    bool add(char c){
        if(!data_||size_>=capacity_)return false;
        data_[size_++]=c;return true;
    }
    bool literal(const char* s){while(*s)if(!add(*s++))return false;return true;}
    bool decimal(uint64_t v){
        char d[20];for(auto& x:d)x='0';
        for(int bit=63;bit>=0;--bit){
            unsigned carry=unsigned((v>>bit)&1u);
            for(int j=19;j>=0;--j){
                const unsigned n=unsigned(d[j]-'0')*2u+carry;
                carry=n>=10u;d[j]=char('0'+n-carry*10u);
            }
        }
        unsigned j=0;while(j<19&&d[j]=='0')++j;
        for(;j<20;++j)if(!add(d[j]))return false;
        return true;
    }
    size_t size() const{return size_;}
private:
    char* data_;size_t capacity_,size_{};
};
struct Event {
    uint64_t hz;
    uint32_t tick;
    uint8_t level;
    unsigned width;
    Shape shape;
    uint32_t session;
    Profile profile;
};
inline const char* shape_name(Shape s){
    if(s==Shape::Narrow)return "NARROW";
    if(s==Shape::Broad)return "BROAD";
    return "UNKNOWN";
}
template<class Sink>
bool csv_row(const Event& e,Sink sink){
    if(e.level>80||!e.width||!e.session||!valid(e.profile))return false;
    char bytes[160];Line l(bytes,sizeof bytes);
    return l.decimal(e.hz)&&l.add(',')&&l.decimal(e.tick)&&l.add(',')&&
           (e.level==80||l.add('-'))&&l.decimal(80u-e.level)&&l.add(',')&&
           l.decimal(e.width)&&l.add(',')&&l.literal(shape_name(e.shape))&&
           l.literal(",UNKNOWN,")&&l.literal(e.level==80?"LIMIT":"NOMINAL")&&l.add(',')&&
           l.decimal(e.session)&&l.add(',')&&l.decimal(e.profile.start_khz)&&l.add(',')&&
           l.decimal(e.profile.stop_khz)&&l.add(',')&&l.decimal(e.profile.lna)&&l.add(',')&&
           l.decimal(e.profile.vga)&&l.add(',')&&l.add('-')&&l.decimal(80u-e.profile.threshold)&&
           l.add('\n')&&sink(bytes,l.size());
}
}
