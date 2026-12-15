// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
#include "setup_cursor.hpp"
int main(){
 using neptun_a05::SetupCursor;
 using neptun_a05::setup_label;
 constexpr unsigned ids[]={4,5,6,10,16,20,21,22,23,11};
 constexpr char labels[][14]={"RF AMP","WINDOW","AVERAGE","FFT SIZE","AUTO PEAK","M1","M2","H1","H2","RF CAL"};
 static_assert(sizeof(ids)/sizeof(ids[0])==SetupCursor::count);
 static_assert(sizeof(labels)/sizeof(labels[0])==SetupCursor::count);
 for(unsigned i=0;i<64;++i){
    const unsigned oldrow=i<5?i:i<9?5+(i-5)/2:i-2;
    assert(SetupCursor::row(i)==oldrow);
    assert(SetupCursor::pair(i)==(i>=5&&i<=8));
    assert(SetupCursor::right(i)==(i==6||i==8));
    assert(SetupCursor::field_at(i)==(i<SetupCursor::count?ids[i]:30u));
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
 assert(c.index==0);c.select(c.next(-1));assert(c.index==SetupCursor::count-1);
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
 assert(SetupCursor::hit(0,SetupCursor::height)==SetupCursor::count);
 assert(!c.select(SetupCursor::count)&&c.index==SetupCursor::count-1);
 using namespace neptun_a05;
 assert(csv_index(u"F7_0000.csv")==0&&csv_index(u"f7_9999.CSV")==9999);
 assert(csv_index(u"F7_0000.nsp")==csv_none&&csv_index(u"F7_0000.nsp",true)==0);
 assert(csv_index(u"f7_9999.NSP",true)==9999&&csv_index(u"F7_1234.csv",true)==1234);
 for(auto name:{u"F7_0000.raw",u"F7_0000.tmp",u"F7_0000.nspx",u"F7_000.nsp"})assert(csv_index(name,true)==csv_none);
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
 assert(csv_with_off(9999,1,0)==csv_off&&csv_with_off(0,-1,9999)==csv_off);
 assert(csv_with_off(csv_off,1,0)==0&&csv_with_off(csv_off,-1,9999)==9999);
 assert(csv_with_off(100,1,500)==500&&csv_with_off(500,-1,100)==100);
 assert(csv_with_off(100,1,100)==csv_off&&csv_with_off(csv_off,1,csv_none)==csv_off);
 CsvDeferred pending;
 pending.select(csv_off,0);assert(pending.active()&&pending.due(2000,2000));pending.cancel();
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
 std::cout<<"F6 DIRECT SET GRID HOST PASS: 10 fields / 29696 hit points; CSV navigation 40000 cases\n";
}
