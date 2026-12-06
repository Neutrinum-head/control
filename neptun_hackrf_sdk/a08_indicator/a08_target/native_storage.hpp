// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Included inside the registered application namespace, after File and model.
#include "profile_storage.hpp"
namespace neptun_indicator::native_storage {
namespace store=profile_storage;
namespace pe=profiles;
class Store {
public:
    bool load(pe::Profile& active,pe::Entry* scratch_entries){
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        bool found=false;
        for(unsigned i=0;i<2;++i){
            uint32_t digest=0;
            if(read_slot(i,scratch,digest)&&(!found||scratch.revision>active.revision)){
                store::adopt(active,scratch);slot_=i;found=true;
            }
        }
        return found;
    }
    bool save(const pe::Profile& active,pe::Entry* scratch_entries){
        const unsigned next=slot_^1u;
        uint32_t expected=0,actual=0;
        {
            File f;
            if(f.create(path(next))||!store::encode(active,&f,write,expected)||f.sync())return false;
            f.close();
        }
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        if(!read_slot(next,scratch,actual)||expected!=actual||scratch.revision!=active.revision)return false;
        slot_=next;return true;
    }
private:
    unsigned slot_{1};
    static std::filesystem::path path(unsigned slot){
        return std::filesystem::path(slot?u"/NEPTUN_INDICATOR_B.NIP":u"/NEPTUN_INDICATOR_A.NIP");
    }
    static bool read(void* ctx,uint8_t* data,size_t n){
        const auto r=static_cast<File*>(ctx)->read(data,n);return r.is_ok()&&r.value()==n;
    }
    static bool write(void* ctx,const uint8_t* data,size_t n){
        const auto r=static_cast<File*>(ctx)->write(data,n);return r.is_ok()&&r.value()==n;
    }
    static bool read_slot(unsigned slot,pe::Profile& p,uint32_t& digest){
        File f;if(f.open(path(slot)))return false;
        return store::decode(p,f.size(),&f,read,digest);
    }
};
}
