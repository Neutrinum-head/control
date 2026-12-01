// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace neptun_profile {
constexpr unsigned max_bands=8, name_bytes=48, max_file=2048;
struct Band { uint64_t start=0,stop=0; char name[name_bytes]{}; };
struct Profile { char name[name_bytes]{}; Band bands[max_bands]{}; unsigned count=0; };
class Reader {
    const char* p_; const char* end_;
    void ws(){while(p_!=end_&&(*p_==' '||*p_=='\r'||*p_=='\n'||*p_=='\t'))++p_;}
    bool take(char c){ws();if(p_==end_||*p_!=c)return false;++p_;return true;}
    bool get(unsigned& v){if(p_==end_)return false;v=static_cast<unsigned char>(*p_++);return true;}
    static unsigned hex(unsigned c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return 16;}
    bool u16(unsigned& v){v=0;for(unsigned j=0;j<4;++j){unsigned c;if(!get(c)||hex(c)==16)return false;v=(v<<4)|hex(c);}return true;}
    static bool byte(char* out,unsigned cap,unsigned& n,unsigned b){if(n+1>=cap)return false;out[n++]=static_cast<char>(b);return true;}
    static bool utf8(char* out,unsigned cap,unsigned& n,unsigned c){
        if(c<32||c==127||c>0x10ffff||(c>=0xd800&&c<=0xdfff))return false;
        if(c<128)return byte(out,cap,n,c);
        if(c<2048)return byte(out,cap,n,0xc0|(c>>6))&&byte(out,cap,n,0x80|(c&63));
        if(c<65536)return byte(out,cap,n,0xe0|(c>>12))&&byte(out,cap,n,0x80|((c>>6)&63))&&byte(out,cap,n,0x80|(c&63));
        return byte(out,cap,n,0xf0|(c>>18))&&byte(out,cap,n,0x80|((c>>12)&63))&&byte(out,cap,n,0x80|((c>>6)&63))&&byte(out,cap,n,0x80|(c&63));
    }
    bool string(char* out,unsigned cap){
        if(!take('"'))return false;
        unsigned n=0,c=0;bool nonblank=false;
        while(get(c)){
            if(c=='"'){out[n]=0;return nonblank;}
            if(c=='\\'){
                if(!get(c))return false;
                if(c=='u'){
                    if(!u16(c))return false;
                    if(c>=0xd800&&c<=0xdbff){
                        unsigned a,b,low;
                        if(!get(a)||a!='\\'||!get(b)||b!='u'||!u16(low)||low<0xdc00||low>0xdfff)return false;
                        c=0x10000+((c-0xd800)<<10)+(low-0xdc00);
                    }
                }else if(c!='"'&&c!='\\'&&c!='/')return false;
            }else if(c>=128){
                unsigned len,min;
                if(c>=0xc2&&c<=0xdf){len=1;min=0x80;c&=31;}
                else if(c>=0xe0&&c<=0xef){len=2;min=0x800;c&=15;}
                else if(c>=0xf0&&c<=0xf4){len=3;min=0x10000;c&=7;}
                else return false;
                for(unsigned i=0;i<len;++i){unsigned b;if(!get(b)||(b&0xc0)!=0x80)return false;c=(c<<6)|(b&63);}
                if(c<min)return false;
            }
            if(!utf8(out,cap,n,c))return false;
            if(c!=' '&&c!=0xa0&&c!=0x1680&&!(c>=0x2000&&c<=0x200a)&&c!=0x2028&&c!=0x2029&&c!=0x202f&&c!=0x205f&&c!=0x3000&&c!=0x85)nonblank=true;
        }
        return false;
    }
    static bool eq(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
    bool number(uint64_t& out){
        ws();if(p_==end_||*p_<'0'||*p_>'9')return false;
        out=0;if(*p_=='0'){++p_;return true;}
        while(p_!=end_&&*p_>='0'&&*p_<='9'){
            unsigned d=static_cast<unsigned>(*p_++-'0');
            // No 64-bit divide: compare the exact quotient and remainder of UINT64_MAX / 10.
            if(out>1844674407370955161ull||(out==1844674407370955161ull&&d>5))return false;
            out=out*10u+d;
        }
        return true;
    }
    bool band(Band& b){
        if(!take('{'))return false;
        unsigned mask=0;
        do {
            char key[16];if(!string(key,sizeof key)||!take(':'))return false;
            unsigned bit;
            if(eq(key,"name")){bit=1;if(!string(b.name,sizeof b.name))return false;}
            else if(eq(key,"start_hz")){bit=2;if(!number(b.start))return false;}
            else if(eq(key,"stop_hz")){bit=4;if(!number(b.stop))return false;}
            else return false;
            if(mask&bit)return false;
            mask|=bit;
        }while(take(','));
        return mask==7&&take('}')&&b.start<b.stop;
    }
    bool bands(Profile& v){
        if(!take('['))return false;
        do {if(v.count==max_bands||!band(v.bands[v.count]))return false;++v.count;}while(take(','));
        return take(']');
    }
public:
    Reader(const char* p,size_t n):p_(p),end_(p+n){}
    // Caller provides separate candidate storage. Failed parses never replace active configuration.
    bool parse(Profile& v){
        v.count=0;if(!take('{'))return false;
        unsigned mask=0;
        do {
            char key[16];if(!string(key,sizeof key)||!take(':'))return false;
            unsigned bit;
            if(eq(key,"name")){bit=1;if(!string(v.name,sizeof v.name))return false;}
            else if(eq(key,"bands")){bit=2;if(!bands(v))return false;}
            else return false;
            if(mask&bit)return false;
            mask|=bit;
        }while(take(','));
        if(mask!=3||!take('}'))return false;
        ws();return p_==end_;
    }
};
// Font support is separate from UTF-8 storage. Display safe ASCII, one '?' per non-ASCII codepoint.
inline void display_name(const char* input,char* out,unsigned cap){
    unsigned n=0;for(const char* p=input;*p&&n+1<cap;++p){
        unsigned c=static_cast<unsigned char>(*p);
        if(c<128)out[n++]=static_cast<char>(c);
        else if((c&0xc0)!=0x80)out[n++]='?';
    }
    out[n]=0;
}
}
