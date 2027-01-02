#include <fstream>
#include <vector>
#include <iostream>
#include <cassert>
#include <cstring>
#include "hlog_cursor.hpp"
using namespace hunter_pro::p03;
struct Input { std::vector<ArchiveFrame> data;uint32_t reads=0; uint32_t frames()const{return data.size();}bool read_at(uint32_t i,ArchiveFrame& f){++reads;if(i>=data.size())return false;f=data[i];return true;} };
int main(int argc,char** argv){uint32_t total=0; for(int a=1;a<argc;++a){
    Input s;std::ifstream in(argv[a],std::ios::binary);ArchiveFrame f{};
    while(in.read(reinterpret_cast<char*>(&f),48)){s.data.push_back(f);}assert(in.gcount()==0);
    std::vector<uint32_t> expected;for(uint32_t i=0;i<s.frames();++i)if((ArchiveEntry::get(s.data[i].bytes)&255)==2)expected.push_back(i);
    HlogCursor<Input> c;assert(c.open(s));assert(s.reads==s.frames());assert(c.info().observations==expected.size());
    assert(c.info().header.word(1)==s.data[0].word(1));assert(c.info().context.word(0)==s.data[1].word(0));assert(c.info().footer.word(0)==expected.size());
    if(expected.empty()){assert(!c.row().ordinal&&!c.move(s,true)&&!c.move(s,false)&&c.valid());}
    else{
        for(unsigned i=0;i<expected.size();++i){assert(c.row().ordinal==i+1&&c.row().physical==expected[i]);assert(!std::memcmp(c.row().frame.bytes,s.data[expected[i]].bytes,48));if(i+1<expected.size())assert(c.move(s,true));}
        assert(!c.move(s,true)&&c.valid());for(unsigned i=expected.size();i>0;--i){assert(c.row().ordinal==i&&c.row().physical==expected[i-1]);if(i>1)assert(c.move(s,false));}
        assert(!c.move(s,false)&&c.valid());
        if(expected.size()>1){s.data[expected[1]].bytes[10]^=1;assert(!c.move(s,true)&&!c.valid());s.data[expected[1]].bytes[10]^=1;}
    }
    assert(s.reads<=s.frames()*3+1);
    s.data[1].bytes[9]^=1;assert(!c.open(s)&&!c.valid());s.data[1].bytes[9]^=1;s.data.pop_back();assert(!c.open(s)&&!c.valid());
    total+=expected.size();std::cout<<argv[a]<<" PASS "<<expected.size()<<" records\n";
}std::cout<<"Total "<<total<<" records; cursor bytes "<<sizeof(HlogCursor<Input>)<<'\n';}
