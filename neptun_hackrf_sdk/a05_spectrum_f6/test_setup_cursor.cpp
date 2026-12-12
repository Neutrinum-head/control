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
 for(unsigned i=0;i<64;++i){
    const unsigned oldrow=i<5?i:i<9?5+(i-5)/2:i<13?i-2:i==13?10:i-3;
    assert(SetupCursor::row(i)==oldrow);
    assert(SetupCursor::pair(i)==((i>=5&&i<=8)||i==12||i==13));
    assert(SetupCursor::right(i)==(i==6||i==8||i==13));
    assert(SetupCursor::field_at(i)==(i<18?ids[i]:30u));
 }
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
 using namespace neptun_a05;
 assert(csv_index(u"F7_0000.csv")==0&&csv_index(u"f7_9999.CSV")==9999);
 for(auto name:{u"",u"F7_",u"F7_012.csv",u"F7_01234.csv",u"F7_012x.csv",u"F7_1234.txt",u"F7_1234.csvx"})assert(csv_index(name)==csv_none);
 for(int direction:{-1,1}){
     for(unsigned anchor=0;anchor<10000;++anchor){
         for(bool include:{false,true}){
             CsvChoice c{anchor,direction,include};
             const unsigned files[]={9234,0,500,100,9999};
             unsigned expect=csv_none;
             for(unsigned step=include?0u:1u;step<=10000;++step){
                 unsigned n=(anchor+10000u+(direction>0?step:10000u-step))%10000u;
                 bool found=false;for(auto f:files)if(f==n){found=true;break;}
                 if(found){expect=n;break;}
             }
             for(auto f:files)c.add(f);
             c.add(csv_none);
             assert(c.result()==expect);
             const unsigned direct=csv_first_candidate(anchor,direction,!include);
             for(auto f:files)if(f==direct)assert(direct==expect);
         }
     }
 }
 CsvChoice empty{0,1,true};assert(empty.result()==csv_none);
 CsvDeferred pending;
 assert(!pending.due(5000,2000));
 pending.select(4,100);
 assert(!pending.due(2099,2000)&&pending.due(2100,2000));
 pending.select(5,2099);
 assert(pending.number==5&&!pending.due(2100,2000)&&!pending.due(4098,2000)&&pending.due(4099,2000));
 pending.cancel();assert(!pending.active()&&!pending.due(9000,2000));
 pending.select(9999,UINT32_MAX-999u);
 assert(!pending.due(999,2000)&&pending.due(1000,2000));
 pending.select(0,1000);assert(pending.number==0&&!pending.due(2999,2000)&&pending.due(3000,2000));
 std::cout<<"F14 CSV DEFERRED SELECTION / RETRIGGER / CANCEL / TICK WRAP HOST PASS\n";
 std::cout<<"F6 DIRECT SET GRID HOST PASS: 18 fields / 55680 hit points; CSV navigation 40000 cases\n";
}
