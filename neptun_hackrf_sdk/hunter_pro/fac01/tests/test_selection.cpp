// SPDX-License-Identifier: GPL-2.0-or-later
#include "selection.hpp"
#include <vector>
#include <string>
#include <map>
#include <cassert>
#include <cstdio>
using namespace ui::external_app::neptun_ui_lab::fac;
struct Volume {
    std::vector<Entry> ops;
    std::map<std::string,unsigned> dirs[2];
    bool after_move=false;
    bool read(unsigned i,Entry& e){if(i>=ops.size())return false;e=ops[i];return true;}
    bool append(unsigned i,const Entry& e){if(i!=ops.size())return false;ops.push_back(e);return true;}
    bool size(unsigned& n){n=ops.size();return true;}
    unsigned checksum(const Entry& e){return fingerprint(seed,reinterpret_cast<const uint8_t*>(&e),60);}
    bool absent(const char* n,bool b){return !dirs[b].count(n);}
    bool identify(const char* n,bool b,Entry& e){
        if(absent(n,b))return false;
        e.frames=8;e.hash=dirs[b].at(n);std::strcpy(e.name,n);return true;
    }
    bool matches(const Entry& e,bool b){return !absent(e.name,b)&&e.hash==dirs[b].at(e.name);}
    bool move(const char* n,bool b){
        assert(absent(n,!b)&&!absent(n,b));dirs[!b][n]=dirs[b].at(n);dirs[b].erase(n);
        return !after_move;
    }
};
int main(){
    Volume v;Selection s;
    v.dirs[0]={{"a",123},{"b",456}};
    assert(s.begin(v)&&s.apply(v,Op::only)&&!s.accept(v,"a",8,123));
    assert(s.toggle(v,"a")&&s.apply(v,Op::exclude));
    assert(!s.accept(v,"a",8,123)&&s.accept(v,"b",8,456));
    assert(s.toggle(v,"b")&&s.accept(v,"b",8,456)); // draft differs
    assert(s.apply(v,Op::only)&&s.accept(v,"b",8,456));
    assert(s.accept(v,"b",8,999)<0);
    uint32_t n=0;uint64_t bytes=0;
    assert(s.batch(v,false,false,n,bytes)&&n==2&&bytes==768);
    v.dirs[1]["a"]=1;
    assert(!s.batch(v,false,true,n,bytes)&&v.dirs[1]["a"]==1);
    v.dirs[1].clear();v.after_move=true;
    assert(!s.batch(v,false,true,n,bytes));
    Selection reboot;v.after_move=false;
    assert(reboot.begin(v)&&reboot.batch(v,false,true,n,bytes)&&n==2);
    assert(v.dirs[0].empty()&&v.dirs[1].size()==2);
    assert(reboot.batch(v,true,true,n,bytes)&&n==2&&v.dirs[1].empty());
    assert(v.dirs[0]["a"]==123&&v.dirs[0]["b"]==456);
    assert(reboot.clear(v)&&reboot.apply(v,Op::only)&&!reboot.accept(v,"a",8,123));
    puts("PASS immutable file selections, conflict, interrupted move, resume and restore");
}
