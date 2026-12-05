// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "setup_cursor.hpp"
int main(){
 using namespace neptun_a05;
 SetupCursor c;
 const unsigned radio[]={4,5,6,10,14,16,20,21,22,23};
 for(unsigned id:radio){assert(c.field()==id);assert(*setup_label(id,false));c.step(1);}
 assert(c.index==0);c.step(-1);assert(c.field()==23);
 c.open(SetupPage::Cal);
 for(unsigned i=11;i<=14;++i){assert(c.field()==i);assert(*setup_label(i,true));c.step(1);}
 assert(c.index==0);
 c.open(SetupPage::Csv);
 for(unsigned i=25;i<=28;++i){assert(c.field()==i);assert(*setup_label(i,false));c.step(1);}
 assert(c.index==0);c.step(-1);assert(c.field()==28);
 c.open(SetupPage::Radio);assert(c.field()==4);
 std::cout<<"F6 NATIVE SET CURSOR HOST PASS\n";
}
