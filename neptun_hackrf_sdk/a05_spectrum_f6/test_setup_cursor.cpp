// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
#include "setup_cursor.hpp"
int main(){
 using neptun_a05::SetupCursor;
 using neptun_a05::setup_label;
 constexpr unsigned ids[]={4,5,6,10,16,20,21,22,23,11,12,13,14,29,25,26,27,28};
 constexpr const char* labels[]={"RF AMP","WINDOW","AVERAGE","FFT SIZE","AUTO PEAK","M1","M2","H1","H2","CAL MODE","REF MHz","INPUT dBm","ADD CAL","CLEAR","CSV FILE","VIEW SAVED","COMPARE","CLEAR COMPARE"};
 static_assert(sizeof(ids)/sizeof(ids[0])==SetupCursor::count);
 static_assert(sizeof(labels)/sizeof(labels[0])==SetupCursor::count);
 SetupCursor c;
 unsigned hits[SetupCursor::count]={};
 for(unsigned i=0;i<SetupCursor::count;++i){
     assert(c.index==i&&c.field()==ids[i]&&std::strcmp(setup_label(i),labels[i])==0);
     assert(std::strlen(setup_label(i))*8<=(SetupCursor::pair(i)?64u:144u));
     unsigned x=SetupCursor::right(i)?116:0,y=SetupCursor::row(i)*16;
     assert(SetupCursor::hit(x,y)==i);
     assert(SetupCursor::hit(x+(SetupCursor::pair(i)?115:231),y+15)==i);
     c.select(c.next(1));
 }
 assert(c.index==0);c.select(c.next(-1));assert(c.index==17);
 assert(c.vertical(1)==SetupCursor::count);
 c.reset();assert(c.vertical(-1)==SetupCursor::count);
 for(int y=0;y<int(SetupCursor::height);++y)for(int x=0;x<int(SetupCursor::width);++x){
     auto i=SetupCursor::hit(x,y);assert(i<SetupCursor::count);
     assert(SetupCursor::row(i)==unsigned(y)/16);++hits[i];
 }
 for(unsigned i=0;i<SetupCursor::count;++i){
     assert(hits[i]==(SetupCursor::pair(i)?116u:232u)*16);
     c.select(i);assert(c.field()==ids[i]);assert(!c.select(i));
     for(int d:{-1,1}){auto v=c.vertical(d);if(v<SetupCursor::count)assert(int(SetupCursor::row(v))==int(SetupCursor::row(i))+d);}
 }
 assert(SetupCursor::hit(-1,0)==SetupCursor::count);
 assert(SetupCursor::hit(232,0)==SetupCursor::count);
 assert(SetupCursor::hit(0,-1)==SetupCursor::count);
 assert(SetupCursor::hit(0,240)==SetupCursor::count);
 assert(!c.select(SetupCursor::count)&&c.index==17);
 std::cout<<"F6 DIRECT SET GRID HOST PASS: 18 fields / 55680 hit points\n";
}
