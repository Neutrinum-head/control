// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
static constexpr uint8_t setup_fields[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_fields"),used))={4,5,6,10,16,20,21,22,23,11};
static constexpr uint8_t setup_geometry[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_geometry"),used))={0,1,2,3,4,21,53,22,54,7};
// 10 directly selectable fields, 8 text rows. RF CAL is read-only status.
// Two marker pairs share rows.
struct SetupCursor {
    static constexpr unsigned count=10, rows=8, width=232, height=rows*16;
    unsigned index{0};
    static constexpr unsigned field_at(unsigned i){
        return i<count?setup_fields[i]:30u;
    }
    unsigned field()const{return field_at(index);}
    static constexpr unsigned row(unsigned i){
        return i<count?setup_geometry[i]&15u:i-2;
    }
    static constexpr bool pair(unsigned i){return i<count&&(setup_geometry[i]&16u);}
    static constexpr bool right(unsigned i){return i<count&&(setup_geometry[i]&32u);}
    static constexpr unsigned hit(int x,int y){
        if(x<0||x>=int(width)||y<0||y>=int(height))return count;
        const unsigned r=unsigned(y)/16,side=x>=int(width/2);
        return r<5?r:r<7?5+2*(r-5)+side:r+2;
    }
    void reset(){index=0;}
    bool select(unsigned i){if(i>=count||i==index)return false;index=i;return true;}
    unsigned next(int d)const{return d<0?(index?index-1:count-1):(index+1==count?0:index+1);}
    unsigned vertical(int d)const{return hit(right(index)?int(width/2):0,(int(row(index))+d)*16);}
};
// Fixed packed labels and byte offsets, in the application-owned namespace.
// No switch-to-pointer table, anonymous string section or pointer relocations.
static constexpr char setup_labels[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_labels"),used))=
    "RF AMP\0" "WINDOW\0" "AVERAGE\0" "FFT SIZE\0" "AUTO PEAK\0" "M1\0" "M2\0" "H1\0" "H2\0" "RF CAL\0";
static constexpr uint8_t setup_label_offsets[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_label_offsets"),used))={0,7,14,22,31,41,44,47,50,53};
static_assert(sizeof(setup_label_offsets)==SetupCursor::count);
static_assert(sizeof(setup_labels)<=256);
inline const char* setup_label(unsigned index){return setup_labels+setup_label_offsets[index<SetupCursor::count?index:0];}
// CSV indices follow F7_0000.csv ... F7_9999.csv. No dependence on FAT order.
constexpr unsigned csv_none=10000,csv_off=10001;
// Selection is independent of the last successfully published trace.
struct CsvDeferred {
    uint32_t changed{0};
    unsigned number{csv_none};
    bool active()const{return number!=csv_none;}
    void cancel(){number=csv_none;}
    void select(unsigned n,uint32_t now){number=n;changed=now;}
    bool due(uint32_t now,uint32_t delay)const{return active()&&uint32_t(now-changed)>=delay;}
};
// Adjacent index is the unique first candidate in circular order.
inline unsigned csv_first_candidate(unsigned n,int direction,bool browsing){
    if(!direction||!browsing)return n;
    return direction<0?(n?n-1:9999u):(n==9999u?0u:n+1);
}
template<class C> unsigned csv_index(const C* p,bool native=false){
    if((p[0]|32)!='f'||p[1]!='7'||p[2]!='_')return csv_none;
    unsigned n=0;
    for(unsigned i=3;i<7;++i){if(p[i]<'0'||p[i]>'9')return csv_none;n=n*10+unsigned(p[i]-'0');}
    if(p[7]!='.')return csv_none;
    if((p[8]|32)=='c'&&(p[9]|32)=='s'&&(p[10]|32)=='v'&&!p[11])return n;
    if(!native||(p[8]|32)!='n'||(p[9]|32)!='s'||(p[10]|32)!='p'||p[11])return csv_none;
    return n;
}
inline unsigned csv_with_off(unsigned anchor,int direction,unsigned next){
    if(next>=csv_none)return csv_off;
    if(anchor<csv_none&&(direction<0?next>=anchor:next<=anchor))return csv_off;
    return next;
}
struct CsvChoice {
    unsigned anchor;
    int direction;
    bool include;
    // Rank by circular distance. A non-inclusive anchor is last, not absent:
    // it must still be returned if it is the only file in the directory.
    unsigned best{csv_none+1},selected{csv_none};
    void add(unsigned n){
        if(n>=csv_none)return;
        int d=int(n)-int(anchor);
        if(direction<0)d=-d;
        if(d<0||(!include&&d==0))d+=int(csv_none);
        if(unsigned(d)<best){best=unsigned(d);selected=n;}
    }
    unsigned result()const{return selected;}
};
}
