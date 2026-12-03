// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <string>
#include <iostream>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "measurement_export.hpp"
#include "spectrum_module.hpp"
#include "stream_export.hpp"
int main(){
    neptun_config::Channel c;c.start_khz=20000;c.stop_khz=7100000;
    assert(neptun_config::valid_request(c));
    neptun_module::Grid g;assert(g.configure(20000000,7100000000LL,7100000000LL,20000000,256,10000000));
    assert(g.count()==708);
    uint8_t bins[256]{};bins[128]=50;
    std::string data;
    auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};
    neptun_export::StreamCapture cap;
    assert(cap.begin(sink,g,c));assert(cap.append(sink,0,bins,256,1,2,9));
    assert(!cap.finish(sink));assert(data.find("\r\nEND,")==std::string::npos);
    data.clear();assert(cap.begin(sink,g,c));
    uint32_t seq=1;
    size_t rows=0;
    for(uint64_t i=0;i<g.count();++i){
        neptun_module::Tile t{};assert(g.tile(i,t));rows+=t.end-t.first;
        assert(cap.append(sink,i,bins,256,seq,seq+1,9));seq+=2;
    }
    assert(cap.finish(sink));assert(data.find("\r\nEND,"+std::to_string(rows)+"\r\n")!=std::string::npos);
    assert(data.find("recording,EXPLICIT_NEW_SWEEP")!=std::string::npos);
    data.clear();assert(cap.begin(sink,g,c));assert(!cap.append(sink,1,bins,256,1,2,9));
    assert(!cap.finish(sink)&&data.find("\r\nEND,")==std::string::npos);
    data.clear();assert(cap.begin(sink,g,c));auto bad=[](const char*,unsigned){return false;};
    assert(!cap.append(bad,0,bins,256,1,2,9));assert(!cap.finish(sink));
    c.start_khz=100000;c.stop_khz=100001;assert(neptun_config::valid_request(c));
    std::cout<<"F7F3 STREAM HOST PASS rows="<<rows<<"\n";
}
