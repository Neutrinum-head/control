// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstring>
#include <cstddef>
#include <cstdint>
namespace ui::external_app::neptun_ui_lab::fac {
// Fixed disk size, streamed. Never serialize a pointer or a C++ bool.
enum class Op:uint32_t {clear=1,mark,unmark,all,exclude,only,move,trashed,restore,restored};
struct Entry {
    char name[48]{};
    uint32_t frames=0,hash=0;
    Op op=Op::clear;
    uint32_t crc=0;
};
static_assert(sizeof(Entry)==64 && offsetof(Entry,crc)==60,"selection layout");
inline uint32_t fingerprint(uint32_t seed,const uint8_t* p,unsigned n){
    while(n--)seed=(seed^*p++)*16777619u;
    return seed;
}
constexpr uint32_t seed=2166136261u;

class Selection {
    uint32_t count_=0,applied_=0;
    Op scope_=Op::all;
    bool good_=false;
    template<class IO> bool append(IO& io,Entry& e,Op op){
        if(!good_||count_>=UINT32_MAX/sizeof(Entry))return false;
        e.op=op;e.crc=io.checksum(e);
        if(!io.append(count_,e)){good_=false;return false;}
        ++count_;return true;
    }
    template<class IO> bool lookup(IO& io,const char* name,uint32_t end,Entry& latest){
        latest={};
        while(end){
            Entry e{};
            if(!io.read(--end,e))return good_=false;
            if(e.op==Op::clear)return true;
            if(e.op<Op::all||e.op>Op::only){
                if(std::strcmp(e.name,name)==0){latest=e;return true;}
            }
        }
        return true;
    }
public:
    Op scope()const{return scope_;}
    bool valid()const{return good_;}
    template<class IO> bool begin(IO& io){
        good_=false;applied_=0;scope_=Op::all;
        if(!io.size(count_))return false;
        for(uint32_t i=0;i<count_;++i){
            Entry e{};
            if(!io.read(i,e))return false;
            if(e.op>=Op::all&&e.op<=Op::only){scope_=e.op;applied_=i;}
        }
        return good_=true;
    }
    template<class IO> bool apply(IO& io,Op mode){
        if(mode<Op::all||mode>Op::only)return false;
        Entry e{};
        if(!append(io,e,mode))return false;
        applied_=count_-1;scope_=mode;return true;
    }
    template<class IO> bool clear(IO& io){
        Entry e{};return append(io,e,Op::clear);
    }
    template<class IO> bool toggle(IO& io,const char* name){
        Entry e{};
        if(!good_||!lookup(io,name,count_,e))return false;
        if(e.op==Op::mark)return append(io,e,Op::unmark);
        if(e.op==Op::move||e.op==Op::restore)return false;
        if(!io.identify(name,false,e))return false;
        return append(io,e,Op::mark);
    }
    // Membership is frozen at APPLY. Validate identity while decoding NHJ.
    template<class IO> int accept(IO& io,const char* name,uint32_t frames,uint32_t hash){
        if(!good_)return -1;
        if(scope_==Op::all)return 1;
        Entry e{};
        if(!lookup(io,name,applied_,e))return -1;
        const bool marked=e.op==Op::mark;
        if(marked&&(e.hash!=hash||e.frames!=frames))return -1;
        return marked==(scope_==Op::only);
    }
    template<class IO> bool batch(IO& io,bool restore,bool execute,uint32_t& total,uint64_t& bytes){
        total=0;bytes=0;
        if(!good_)return false;
        const auto stop=count_;
        const auto intent=restore?Op::restore:Op::move;
        const auto eligible=restore?Op::trashed:Op::mark;
        for(uint32_t i=0;i<stop;++i){
            Entry e{};
            if(!io.read(i,e))return good_=false;
            if(e.op!=eligible&&e.op!=intent)continue;
            // Process only the last transition per key in the frozen snapshot.
            bool superseded=false;
            for(uint32_t j=i+1;j<stop;++j){
                Entry later{};
                if(!io.read(j,later))return good_=false;
                if((!restore&&e.op==Op::mark&&later.op==Op::clear)||
                   (later.name[0]&&!std::strcmp(e.name,later.name))){superseded=true;break;}
            }
            if(superseded)continue;
            if(!execute){++total;bytes+=uint64_t(e.frames)*48;continue;}
            if(e.op!=intent){
                if(!io.matches(e,restore)||!io.absent(e.name,!restore))return false;
                if(!append(io,e,intent))return false;
            }
            // A persisted intent may already have been performed before power loss.
            if(io.matches(e,restore)){
                if(!io.absent(e.name,!restore)||!io.move(e.name,restore))return false;
            }
            if(!io.absent(e.name,restore)||!io.matches(e,!restore))return false;
            if(!append(io,e,restore?Op::restored:Op::trashed))return false;
            ++total;bytes+=uint64_t(e.frames)*48;
        }
        return true;
    }
};
}
