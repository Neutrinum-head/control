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
inline const char* setup_label(unsigned id){
    switch(id){
    case 4:return "RF AMP";
    case 5:return "WINDOW";
    case 6:return "AVERAGE";
    case 10:return "FFT SIZE";
    case 11:return "CAL MODE";
    case 12:return "REF MHz";
    case 13:return "INPUT dBm";
    case 14:return "ADD CAL";
    case 16:return "AUTO PEAK";
    case 20:return "M1";
    case 21:return "M2";
    case 22:return "H1";
    case 23:return "H2";
    case 25:return "CSV FILE";
    case 26:return "VIEW SAVED";
    case 27:return "COMPARE";
    case 28:return "CLEAR COMPARE";
    case 29:return "CLEAR";
    default:return "INVALID";
    }
}
}
