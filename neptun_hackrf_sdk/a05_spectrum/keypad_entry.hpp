// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// MHz decimal input, 4 whole + 6 fractional digits, exact integer Hz.
// This is an input buffer, not a frequency-domain or RF limit.
// Touch release coordinates may be invalid after the native filter reset.
// Latch the Start key and use the last Move to determine whether it is armed.
struct KeypadTouch {
    unsigned key=15;
    bool armed=false;
    void reset(){key=15;armed=false;}
    void start(unsigned hit){if(key==15&&hit<15){key=hit;armed=true;}}
    unsigned end(){const unsigned hit=armed?key:15;reset();return hit;}
    void move(int x,int y);
};
struct KeypadEntry {
    char chars[11];
    unsigned length,action;
    bool error,fresh;
    __attribute__((always_inline)) KeypadEntry(){reset();}
    void reset(){length=0;action=0;error=false;fresh=false;}
    // Exact MHz prefill; no 64-bit division and no locale/heap dependency.
    bool prefill(int64_t value){
        reset();
        if(value<0||value>9999999999LL)return false;
        char digits[10];for(auto& d:digits)d='0';
        const uint64_t n=uint64_t(value);
        for(int bit=33;bit>=0;--bit){
            unsigned carry=unsigned((n>>bit)&1u);
            for(int j=9;j>=0;--j){
                const unsigned v=unsigned(digits[j]-'0')*2u+carry;
                carry=v>=10u?1u:0u;digits[j]=char('0'+v-carry*10u);
            }
        }
        unsigned begin=0,end=10;
        while(begin<3&&digits[begin]=='0')++begin;
        while(end>4&&digits[end-1]=='0')--end;
        for(unsigned i=begin;i<end;++i){
            if(i==4)chars[length++]='.';
            chars[length++]=digits[i];
        }
        fresh=true;return true;
    }
    // Shared hit-test and paint geometry. Two/four pixel gutters are inert.
    static constexpr unsigned hit(int x,int y){
        return x>=0&&x<231&&y>=48&&y<238&&x%77<76&&(y-48)%38<34
            ?unsigned((y-48)/38*3+x/77):15u;
    }
    int64_t hz() const{
        uint64_t v=0;unsigned fractional=0,digits=0;bool dot=false;
        for(unsigned i=0;i<length;++i){
            const char c=chars[i];
            if(c=='.'){dot=true;continue;}
            v=v*10u+unsigned(c-'0');++digits;if(dot)++fractional;
        }
        if(!digits||error)return -1;
        while(fractional++<6)v*=10u;
        return int64_t(v);
    }
    void key(unsigned k){
        if(action)return;
        if(k==14){action=2;return;}
        if(k==12){reset();return;}
        if(k==11){fresh=false;if(length)--length;error=false;return;}
        if(k==13){if(hz()>=0)action=1;else error=true;return;}
        if(k>10||error)return;
        if(fresh)reset();
        unsigned whole=0,frac=0;bool dot=false;
        for(unsigned i=0;i<length;++i){if(chars[i]=='.')dot=true;else if(dot)++frac;else ++whole;}
        if((k==9&&dot)||(k!=9&&(!dot?whole>=4:frac>=6))||length>=sizeof chars){error=true;return;}
        chars[length++]=k==9?'.':k==10?'0':char('1'+k);
    }
};
inline void KeypadTouch::move(int x,int y){
    if(key>=15)return;
    const unsigned hit=KeypadEntry::hit(x,y);
    const int bx=int(key%3)*77,by=48+int(key/3)*38;
    // A gutter can tolerate jitter, but never reassign a gesture to a neighbour.
    armed=hit==key||(hit==15&&x>=bx-3&&x<bx+79&&y>=by-3&&y<by+37);
}
}
