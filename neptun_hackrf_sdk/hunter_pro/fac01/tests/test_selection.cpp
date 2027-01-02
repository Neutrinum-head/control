// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "selection.hpp"
#include <vector>
#include <string>
#include <map>
#include <cassert>
#include <cstdio>
using namespace ui::external_app::neptun_ui_lab::fac;
struct Volume {
    std::map<std::string,unsigned> dirs[2];
    std::map<std::string,unsigned> flags;
    unsigned applied=0;
    bool after_move=false;
    bool scope(unsigned& mode){mode=applied;return true;}
    bool publish(unsigned old,unsigned value){assert(old==applied);applied=value;return true;}
    bool flag(const Entry& e,unsigned f){assert(flags.at(e.name)==e.flags);flags[e.name]=f;return true;}
    bool tag(const char* name,Entry& e){
        std::strcpy(e.name,name);
        e.frames=8;e.hash=name[0]=='a'?123:456;
        e.flags=flags.at(name);return true;
    }
    int next_tag(Entry& e){
        const auto it=flags.upper_bound(e.name);
        if(it==flags.end())return 0;
        return tag(it->first.c_str(),e)?1:-1;
    }
    bool absent(const char* n,bool b){return !dirs[b].count(n);}
    bool identify(const char* n,bool b,Entry& e){
        if(absent(n,b))return false;
        e.frames=8;e.hash=dirs[b].at(n);std::strcpy(e.name,n);return true;
    }
    bool matches(const Entry& e,bool b){return !absent(e.name,b)&&e.hash==dirs[b].at(e.name);}
    bool purge(const Entry& e){
        assert((e.flags&25)==17&&matches(e,true)&&absent(e.name,false));
        return dirs[1].erase(e.name)&&flags.erase(e.name);
    }
    bool move(const char* n,bool b){
        assert(absent(n,!b)&&!absent(n,b));dirs[!b][n]=dirs[b].at(n);dirs[b].erase(n);
        return !after_move;
    }
};
int main(){
    Volume v;Selection s;
    v.dirs[0]={{"a",123},{"b",456}};v.flags={{"a",0},{"b",0}};
    assert(s.begin(v)&&s.apply(v,Op::only)&&!s.accept(v,"a",8,123));
    assert(s.mark_all(v,false)&&s.mark_all(v,false)&&!s.accept(v,"b",8,456));
    assert(s.mark_all(v,true)&&s.toggle(v,"a",true)&&s.toggle(v,"a",true));
    assert((v.flags["a"]&1)&&!(v.flags["b"]&1)&&s.apply(v,Op::exclude));
    assert(!s.accept(v,"a",8,123)&&s.accept(v,"b",8,456));
    assert(s.toggle(v,"b")&&s.accept(v,"b",8,456)); // draft differs
    assert(s.apply(v,Op::only)&&s.accept(v,"b",8,456));
    assert(s.accept(v,"b",8,999)<0);
    uint32_t n=0;uint64_t bytes=0;
    assert(s.batch(v,1,false,n,bytes)&&n==2&&bytes==768);
    v.dirs[1]["a"]=1;
    assert(!s.batch(v,1,true,n,bytes)&&v.dirs[1]["a"]==1);
    v.dirs[1].clear();v.after_move=true;
    assert(!s.batch(v,1,true,n,bytes));
    Selection reboot;v.after_move=false;
    assert(reboot.begin(v)&&reboot.batch(v,1,true,n,bytes)&&n==2);
    assert(v.dirs[0].empty()&&v.dirs[1].size()==2);
    assert(reboot.batch(v,2,true,n,bytes)&&!n);
    assert(reboot.mark_all(v,false,true));
    assert(reboot.batch(v,2,true,n,bytes)&&n==2&&v.dirs[1].empty());
    assert(v.dirs[0]["a"]==123&&v.dirs[0]["b"]==456);
    assert(reboot.clear(v)&&reboot.apply(v,Op::only)&&!reboot.accept(v,"a",8,123));
    puts("PASS immutable file selections, conflict, interrupted move, resume and restore");
}
