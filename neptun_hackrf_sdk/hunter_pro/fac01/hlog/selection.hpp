// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include "event.hpp"
namespace ui::external_app::neptun_ui_lab::fac {
enum class Op:uint8_t {all,exclude,only};
struct Entry {char name[48]{};uint32_t frames=0,hash=0;unsigned flags=0;};
// Only HUNTER creates files. A marker has a draft bit, two snapshot bits
// and a two-bit move state. Scope selects the currently committed snapshot.
class Selection {
    static constexpr unsigned draft=1, moving=8, trashed=16, restoring=24;
    unsigned mode_=0;unsigned mask_=0;Op live_=Op::all;
    bool good_=false;
    uint32_t digest_=0;
    unsigned active()const{return 2u<<(mode_&1u);}
    template<class IO> bool set(IO& io,Entry& e,unsigned flags){
        if(e.flags==flags)return true;
        if(!io.flag(e,flags))return good_=false;
        e.flags=flags;return true;
    }
    template<class IO> bool snapshot(IO& io,unsigned edit,Op op){
        if(!good_)return false;
        Entry e{};
        const unsigned bank=active()^6u;
        while(true){
            const int found=io.next_tag(e);
            if(found<0)return good_=false;
            if(!found)break;
            unsigned next=(e.flags&~bank)|((e.flags&draft)&&e.flags<moving?bank:0);
            if(edit){
                if((e.flags&24u)!=(edit==4?trashed:0u))continue;
                next=edit==1?e.flags&~draft:edit==3?e.flags^draft:e.flags|draft;
                if((next&draft)&&!io.matches(e,edit==4))return false;
            }
            if(!set(io,e,next))return false;
        }
        if(edit)return true;
        const unsigned to=(unsigned(op)<<1)|((mode_^1)&1);
        if(!io.publish(mode_,to))return good_=false;
        mode_=to;query(op,active());return true;
    }
public:
    Op scope()const{return Op(mode_>>1);}
    Op filter()const{return live_;}
    bool valid()const{return good_;}
    template<class IO> bool begin(IO& io){good_=io.scope(mode_)&&mode_<6;query(scope(),active());return good_;}
    template<class IO> bool apply(IO& io,Op mode){return snapshot(io,false,mode);}
    template<class IO> bool clear(IO& io){return snapshot(io,true,Op::all);}
    template<class IO> bool mark_all(IO& io,bool invert,bool trash=false){return snapshot(io,trash?4:invert?3:2,Op::all);}
    template<class IO> bool toggle(IO& io,const char* name,bool mark=false,bool trash=false){
        Entry e{};
        return good_&&io.tag(name,e)&&(e.flags&24u)==(trash?trashed:0u)&&io.matches(e,trash)&&set(io,e,mark?e.flags|draft:e.flags^draft);
    }
    // A query may supersede the saved bank without publishing or editing it.
    void query(Op op,unsigned mask=draft){live_=op;mask_=mask;}
    template<class IO> int accept(IO& io,const char* name,uint32_t frames,uint32_t hash){
        if(!good_)return -1;
        if(filter()==Op::all)return 1;
        Entry e{};
        if(!io.tag(name,e)||e.frames!=frames||e.hash!=hash||e.flags>=moving)return -1;
        return bool(e.flags&mask_)==(filter()==Op::only);
    }
    template<class IO> bool confirm(IO& io,unsigned op,uint32_t& total,uint64_t& bytes){
        const auto expected=digest_;
        return batch(io,op,false,total,bytes)&&digest_==expected&&batch(io,op,true,total,bytes);
    }
    template<class IO> bool batch(IO& io,unsigned op,bool execute,uint32_t& total,uint64_t& bytes){
        const bool restore=op!=1,erase=op==3;
        uint32_t digest=fac::seed;
        total=0;bytes=0;
        if(!good_)return false;
        Entry e{};
        while(true){
            const auto found=io.next_tag(e);
            if(found<0)return good_=false;
            if(!found){digest_=digest;return true;}
            const unsigned state=e.flags&24u, intent=restore?restoring:moving;
            if(state!=intent&&(!(e.flags&draft)||state!=(restore?trashed:0u)))continue;
            if(erase&&state!=trashed)return false;
            if(!execute){
                digest=fac::fingerprint(digest^e.frames^e.hash,reinterpret_cast<const uint8_t*>(e.name),std::strlen(e.name)+1);
            }else{
                if(erase){if(!io.purge(e))return false;}
                else {
                    const bool present=io.matches(e,restore);
                    if(present&&!io.absent(e.name,!restore))return false;
                    if(state!=intent&&(!present||!set(io,e,(e.flags&7u)|intent)))return false;
                    if(present&&!io.move(e.name,restore))return false;
                    if(!io.absent(e.name,restore)||!io.matches(e,!restore))return false;
                    if(!set(io,e,(e.flags&6u)|(restore?0u:trashed)))return false;
                }
            }
            ++total;bytes+=uint64_t(e.frames)*48;
        }
    }
};
}
