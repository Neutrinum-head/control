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
    const Profile p{6000000,7100000,16,16,30};uint8_t data[profile_bytes];Profile q{};
    assert(encode(p,data,sizeof data)&&decode(data,sizeof data,q));
    assert(q.start_khz==p.start_khz&&q.stop_khz==p.stop_khz&&q.threshold==p.threshold);
    for(unsigned i=0;i<sizeof data;++i){data[i]^=1;assert(!decode(data,sizeof data,q));data[i]^=1;}
    assert(!encode({1,2,7,16,30},data,sizeof data));
    assert(!decode(data,sizeof data-1,q));
    std::string csv;assert(csv_row({7100000000ULL,4294967295u,42,3,Shape::Broad,7,p},
        [&](const char* s,size_t n){csv.assign(s,n);return true;}));
    assert(csv=="7100000000,4294967295,-38,3,BROAD,UNKNOWN,NOMINAL,7,6000000,7100000,16,16,-50\n");
    assert(!csv_row({1,0,81,1,Shape::Unknown,1,p},[](const char*,size_t){return true;}));
    char d[20];Line l(d,sizeof d);assert(l.decimal(UINT64_MAX));
    assert(std::string(d,l.size())=="18446744073709551615"&&!l.add('x'));
    std::cout<<"HUNTER_NATIVE_LOGIC_HOST_PASS\n";
}
