// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// MHz decimal input, 4 whole + 6 fractional digits, exact integer Hz.
// This is an input buffer, not a frequency-domain or RF limit.
struct KeypadEntry {
    char chars[11];
    unsigned length,action;
    bool error;
    __attribute__((always_inline)) KeypadEntry(){reset();}
    void reset(){length=0;action=0;error=false;}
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
        if(k==11){if(length)--length;error=false;return;}
        if(k==13){if(hz()>=0)action=1;else error=true;return;}
        if(k>10||error)return;
        unsigned whole=0,frac=0;bool dot=false;
        for(unsigned i=0;i<length;++i){if(chars[i]=='.')dot=true;else if(dot)++frac;else ++whole;}
        if((k==9&&dot)||(k!=9&&(!dot?whole>=4:frac>=6))||length>=sizeof chars){error=true;return;}
        chars[length++]=k==9?'.':k==10?'0':char('1'+k);
    }
};
}
