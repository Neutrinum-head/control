// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// 18 directly selectable fields, 15 text rows, no scrolling or page state.
// Two marker pairs and the calibration action pair share rows.
struct SetupCursor {
    static constexpr unsigned count=18, rows=15, width=232, height=rows*16;
    unsigned index{0};
    static constexpr unsigned field_at(unsigned i){
        return i<3?4+i:i==3?10:i==4?16:i<9?15+i:i<13?2+i:i==13?29:i<18?11+i:30;
    }
    unsigned field()const{return field_at(index);}
    static constexpr unsigned row(unsigned i){
        return i<5?i:i<9?5+(i-5)/2:i<13?i-2:i==13?10:i-3;
    }
    static constexpr bool pair(unsigned i){return (i>=5&&i<=8)||i==12||i==13;}
    static constexpr bool right(unsigned i){return i==6||i==8||i==13;}
    static constexpr unsigned hit(int x,int y){
        if(x<0||x>=int(width)||y<0||y>=int(height))return count;
        const unsigned r=unsigned(y)/16,side=x>=int(width/2);
        return r<5?r:r<7?5+2*(r-5)+side:r<10?r+2:r==10?12+side:r+3;
    }
    void reset(){index=0;}
    bool select(unsigned i){if(i>=count||i==index)return false;index=i;return true;}
    unsigned next(int d)const{return d<0?(index?index-1:count-1):(index+1==count?0:index+1);}
    unsigned vertical(int d)const{return hit(right(index)?int(width/2):0,(int(row(index))+d)*16);}
};
// Fixed packed labels and byte offsets, in the application-owned namespace.
// No switch-to-pointer table, anonymous string section or pointer relocations.
static constexpr char setup_labels[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_labels"),used))=
    "RF AMP\0" "WINDOW\0" "AVERAGE\0" "FFT SIZE\0" "AUTO PEAK\0" "M1\0" "M2\0" "H1\0" "H2\0" "CAL MODE\0" "REF MHz\0" "INPUT dBm\0" "ADD CAL\0" "CLEAR\0" "CSV FILE\0" "VIEW SAVED\0" "COMPARE\0" "CLEAR COMPARE\0";
static constexpr uint8_t setup_label_offsets[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.setup_label_offsets"),used))={0,7,14,22,31,41,44,47,50,53,62,70,80,88,94,103,114,122};
static_assert(sizeof(setup_label_offsets)==SetupCursor::count);
static_assert(sizeof(setup_labels)<=256);
inline const char* setup_label(unsigned index){return setup_labels+setup_label_offsets[index<SetupCursor::count?index:0];}
}
