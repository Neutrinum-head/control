// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::menu_routes {
// One routing table for display, focus, and action authorization.
// Low seven bits identify a field; bit seven permits an edit.
// 47..52 denote the six profile overview entries; 127 is blank.
constexpr uint8_t edit_bit=128,blank=127;
constexpr uint8_t edit(uint8_t field){return field|edit_bit;}
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.menu_routes"),used))
#endif
static constexpr uint8_t rows[11][6]={
    {edit(0),edit(1),edit(2),edit(3),edit(4),edit(5)},   // SET RF
    {edit(10),edit(42),edit(43),edit(44),45,46},       // SET GENERAL
    {edit(12),edit(13),edit(14),edit(15),edit(16),edit(17)}, // PROFILE SCALE
    {18,19,20,21,22,23},                             // LAST DIAG
    {blank,blank,blank,blank,blank,blank},             // retired duplicate TIMING
    {edit(30),blank,blank,blank,blank,blank},       // CAL: terminated ZERO
    {36,edit(37),edit(38),edit(39),edit(40),edit(41)}, // CHANNEL
    {edit(47),edit(48),edit(49),edit(50),edit(51),edit(52)}, // PROFILE
    {blank,blank,blank,blank,blank,blank},             // retired static DSP placeholders
    {57,58,59,60,61,62},                             // RX TIMING
    {edit(0),edit(1),edit(2),edit(3),edit(10),11}      // PROFILE RF / BAND FIT read-only
};
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline uint8_t route(bool settings,unsigned page,unsigned row){
    if(page>9||row>5)return blank;
    return rows[page==0&&!settings?10:page][row];
}
constexpr bool channel_nav(bool settings,unsigned page){return settings?page>=3&&page!=5:page!=7;}
enum PageBit:uint8_t {ChannelNav=1,Overview=2,General=4,Diagnostic=8,Cal=16,Timing=32,Preview=64};
constexpr uint8_t page_bits_oracle(bool settings,unsigned page){
    return uint8_t((channel_nav(settings,page)?ChannelNav:0)|
        (page==7?Overview:0)|(settings&&page<2?General:0)|
        (page==3||page==4?Diagnostic:0)|(settings&&page==5?Cal:0)|
        (page==9?Timing:0)|(!settings&&page!=7?Preview:0));
}
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.menu_page_bits"),used))
#endif
static constexpr uint8_t page_bits[2][10]={
    {65,65,65,73,73,65,65,2,65,97},
    {4,4,0,9,9,16,1,3,1,33}
};
constexpr uint8_t attributes(bool settings,unsigned page){
    return page<10?page_bits[settings][page]:page_bits_oracle(settings,page);
}
constexpr bool page_bits_exact(){
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<10;++i)
        if(attributes(s,i)!=page_bits_oracle(s,i))return false;
    return true;
}
static_assert(page_bits_exact(),"every page attribute preserved");
static_assert(!channel_nav(true,0)&&!channel_nav(true,1)&&!channel_nav(true,5)&&channel_nav(true,8),"SET channel selection");
// A checkpoint every eight NUL-terminated labels. At most seven short
// strings are scanned; no allocation, copy, mutable storage or new literals.
// Called by the stopped menu, never inside an RX/DSP loop.
constexpr const char* label_at(const char* pool,const uint16_t (&checkpoint)[8],unsigned n){
    if(n>=64)n=35;
    const char* p=pool+checkpoint[n>>3];
    for(unsigned left=n&7u;left;--left)while(*p++){}
    return p;
}
// Shared stopped-profile / RF encoder arithmetic. Preconditions:
 // count > 0, 0 <= v < count, small menu domains (at most 32).
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline int wrap(int v,int delta,int count){
    // One remainder; valid input gives -count < n < 2*count.
    // Works for INT_MIN/INT_MAX encoder deltas without overflow.
    const int n=v+delta%count;
    return n<0?n+count:n>=count?n-count:n;
}
inline unsigned channel_step(unsigned v,unsigned count,bool previous){
    return previous?(v?v-1:count-1):(v+1==count?0:v+1);
}
constexpr unsigned field(uint8_t code){return code&127u;}
constexpr bool editable(uint8_t code){return (code&edit_bit)!=0;}
// Compact, pointer-free dispatch shared by drawing and action admission.
// Existing route bytes remain the sole authority for edit permission.
enum class Kind:uint8_t {Blank,RF,General,Identity,Overview,Scale,Tone,Sound,Diagnostic,Cal,Timing,Info};
struct Field {uint8_t code;Kind kind;};
static_assert(sizeof(Field)==2,"compact field descriptor");
constexpr Field describe_code(bool settings,unsigned page,uint8_t code){
    const unsigned n=field(code);
    return {code,n==blank?Kind::Blank:
        page==7?Kind::Overview:page==6?Kind::Identity:
        settings&&page==5?Kind::Cal:
        page==9?Kind::Timing:
        n<=5||n==10?Kind::RF:
        settings&&page<2?Kind::General:
        n>=12&&n<=15?Kind::Scale:n==16?Kind::Tone:n==17?Kind::Sound:
        n>=18&&n<=26?Kind::Diagnostic:Kind::Info};
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline Field describe(bool settings,unsigned page,unsigned row){
    if(page>9||row>5)return {blank,Kind::Blank};
    return describe_code(settings,page,rows[page==0&&!settings?10:page][row]);
}
constexpr bool available(bool general,Field d,unsigned row,unsigned index,unsigned count){
    return general||(d.kind==Kind::Overview?row<count:index<count);
}
constexpr uint8_t dirty_rows(uint8_t code,unsigned row){
    const unsigned n=field(code);
    return row>=6?0:n>=12&&n<=15?uint8_t(3u<<(row&~1u)):uint8_t(1u<<row);
}
constexpr uint8_t dirty_rows(Field d,unsigned row){return dirty_rows(d.code,row);}
// Exact bounded integer adjustment, including extreme encoder deltas.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline int bounded(int v,int delta,int lo,int hi){
#if defined(__ARM_ARCH_6M__) && !defined(NEPTUN_RF_CAL_ROLE)
    // All native callers have bounded small UI endpoints.
    if(delta>hi-lo)delta=hi-lo;
    if(delta<lo-hi)delta=lo-hi;
    const int upper=hi-delta,lower=lo-delta;
    if(v<lower)return lo;
    if(v>upper)return hi;
    return v+delta;
#else
    if(delta>hi-lo)delta=hi-lo;
    if(delta<lo-hi)delta=lo-hi;
    // v is either a validated scalar or an explicitly checked conversion.
    // Saturate addition at INT limits without evaluating signed overflow.
    if(delta>0&&v>INT32_MAX-delta)return hi;
    if(delta<0&&v<INT32_MIN-delta)return lo;
    const int n=v+delta;return n<lo?lo:n>hi?hi:n;
#endif
}
// Two diagnostic pages, with retired page IDs returning to SET.
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.menu_next"),used))
#endif
static constexpr uint8_t page_next[2][10]={
    {2,7,7,7,7,7,0,6,7,7},
    {1,3,0,9,0,0,0,0,0,5}
};
constexpr unsigned next(bool settings,unsigned page){
    return page<10?page_next[settings][page]:settings?0:7;
}
}
