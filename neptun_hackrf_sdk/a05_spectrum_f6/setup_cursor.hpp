// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// One native editor reused across three pages. Stable field IDs preserve
// the previously qualified validation and RF-off transaction boundary.
enum class SetupPage:uint8_t { Radio,Cal,Csv };
struct SetupCursor {
    SetupPage page{SetupPage::Radio};
    unsigned index{0};
    unsigned rows()const{return page==SetupPage::Csv?4u:settings_rows(page==SetupPage::Cal);}
    unsigned field()const{return page==SetupPage::Csv?25u+index:settings_row(page==SetupPage::Cal,index);}
    void open(SetupPage p){page=p;index=0;}
    void step(int d){const unsigned n=rows();index=d<0?(index+n-1)%n:(index+1)%n;}
};
inline const char* setup_label(unsigned id,bool cal){
    switch(id){
    case 4:return "RF AMP";
    case 5:return "WINDOW";
    case 6:return "AVERAGE";
    case 10:return "FFT SIZE";
    case 11:return "CAL MODE";
    case 12:return "REF MHz";
    case 13:return "INPUT dBm";
    case 14:return cal?"CAL POINT / CLEAR":"CALIBRATION";
    case 16:return "AUTO PEAK";
    case 20:return "M1";
    case 21:return "M2";
    case 22:return "H1";
    case 23:return "H2";
    case 25:return "F7 FILE NUMBER";
    case 26:return "VIEW SAVED";
    case 27:return "COMPARE WITH LIVE";
    case 28:return "CLEAR COMPARE";
    default:return "INVALID";
    }
}
}
