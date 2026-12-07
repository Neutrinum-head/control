// SPDX-License-Identifier: GPL-2.0-or-later
#include "lab_features.hpp"
#include "profile_csv.hpp"
#include <cassert>
#include <string>
#include <iostream>
using namespace hunter_bench;
int main(){
    uint8_t b[8]={0,40,42,0,60,60,60,0};unsigned count=0;
    assert(features(b,8,0,8,30,[&](Feature f){
        ++count;
        if(count==1)assert(f.first==1&&f.last==3&&f.peak==2&&f.shape==Shape::Narrow);
        if(count==2)assert(f.first==4&&f.last==7&&f.shape==Shape::Broad);
        return true;
    }));
    assert(count==2);
    assert(features(b,8,1,7,30,[](Feature f){assert(f.shape==Shape::Unknown);return true;}));
    b[7]=81;assert(!features(b,8,0,7,30,[](Feature){return true;}));b[7]=0;
    assert(!features(b,8,0,8,30,[](Feature){return false;}));
    assert(!features(b,8,0,8,0,[](Feature){return true;}));
    assert(!features(b,8,3,3,30,[](Feature){return true;}));
    const Profile p{6000000,7100000,16,16,30,ProfileKind::Lab,10000};uint8_t data[profile_bytes];Profile q{};
    assert(encode(p,data,sizeof data)&&decode(data,sizeof data,q));
    assert(q.start_khz==p.start_khz&&q.stop_khz==p.stop_khz&&q.threshold==p.threshold&&q.kind==ProfileKind::Lab&&q.step_khz==10000);
    for(unsigned i=0;i<sizeof data;++i){data[i]^=1;assert(!decode(data,sizeof data,q));data[i]^=1;}
    data[3]=1;for(unsigned i=15;i<20;++i)data[i]=0;put32(data+20,hash(data,20));
    assert(decode(data,sizeof data,q)&&q.kind==ProfileKind::Custom&&q.step_khz==1000);
    assert(!encode({1,2,7,16,30},data,sizeof data));
    assert(!encode({1,2,16,16,30,ProfileKind(5),1000},data,sizeof data));
    assert(!encode({1,2,16,16,30,ProfileKind::Lab,123},data,sizeof data));
    char display[30];const Event example{7100000000ULL,1,42,3,Shape::Broad,1,p};
    assert(row(example,display,sizeof display)&&std::string(display)=="7100.000 BROAD -38 NOM");
    assert(!row(example,display,4));
    assert(log_position(0,99,1)==0&&log_position(1,99,1)==0);
    assert(log_position(32,31,1)==31&&log_position(32,0,-1)==0);
    assert(log_position(32,15,-1)==14&&log_position(32,15,1)==16);
    assert(!decode(data,sizeof data-1,q));
    std::string csv;assert(csv_row({7100000000ULL,4294967295u,42,3,Shape::Broad,7,p},
        [&](const char* s,size_t n){csv.assign(s,n);return true;}));
    assert(csv=="7100000000,4294967295,-38,3,BROAD,UNKNOWN,NOMINAL,7,6000000,7100000,16,16,-50,LAB,10000\n");
    assert(!csv_row({1,0,81,1,Shape::Unknown,1,p},[](const char*,size_t){return true;}));
    char d[20];Line l(d,sizeof d);assert(l.decimal(UINT64_MAX));
    assert(std::string(d,l.size())=="18446744073709551615"&&!l.add('x'));
    for(uint64_t value:{0ULL,1ULL,9ULL,10ULL,99ULL,100ULL,999ULL,1000ULL,
        9999ULL,10000ULL,99999ULL,100000ULL,999999ULL,1000000ULL,
        9999999ULL,10000000ULL,99999999ULL,100000000ULL,
        999999999ULL,1000000000ULL,4294967295ULL,4294967296ULL,
        7100000000ULL,18446744073709551615ULL}){
        char out[20];Line line(out,sizeof out);
        assert(line.decimal(value)&&std::string(out,line.size())==std::to_string(value));
    }
    char tiny[1];Line short_line(tiny,sizeof tiny);assert(!short_line.decimal(10));
    char cell[5];assert(padded_cell("AB",2,cell,5)&&std::string(cell,5)=="AB   ");
    assert(padded_cell("",0,cell,5)&&std::string(cell,5)=="     ");
    assert(!padded_cell("123456",6,cell,5));
    for(unsigned a=0;a<=86;++a)for(unsigned b=0;b<=86;++b){
        const auto d=bar_delta(a,b);
        bool pixels[86]{};for(unsigned y=0;y<a;++y)pixels[y]=true;
        assert(!d.erase_count||d.erase_from+d.erase_count<=86);
        assert(!d.draw_count||d.draw_from+d.draw_count<=86);
        for(unsigned y=d.erase_from;y<d.erase_from+d.erase_count;++y)pixels[y]=false;
        for(unsigned y=d.draw_from;y<d.draw_from+d.draw_count;++y)pixels[y]=true;
        for(unsigned y=0;y<86;++y)assert(pixels[y]==(y<b));
    }
    unsigned col=0;
    assert(marker_index(6000000000ULL,6000000,7100000,col)&&col==0);
    assert(marker_index(7100000000ULL,6000000,7100000,col)&&col==119);
    assert(!marker_index(7100000001ULL,6000000,7100000,col));
    assert(!marker_index(5999999999ULL,6000000,7100000,col));
    assert(!marker_index(1,0,0,col));
    Event a{6000000000ULL,1,40,1,Shape::Narrow,1,p};
    Event repeat=a;repeat.tick=2;repeat.level=60;
    assert(same_observation(a,repeat));repeat.session=2;assert(!same_observation(a,repeat));
    Event records[3]={a,repeat,example};records[2].session=1;
    uint8_t marks[marker_columns]{};
    event_markers(records,3,1,6000000,7100000,marks);
    assert(marks[0]==31&&marks[119]==32);
    records[1].session=1;
    event_markers(records,3,1,6000000,7100000,marks);
    assert(marks[0]==46);
    event_markers(records,3,3,6000000,7100000,marks);
    for(auto mark:marks)assert(mark==0);
    std::cout<<"HUNTER_NATIVE_LOGIC_HOST_PASS\n";
}
