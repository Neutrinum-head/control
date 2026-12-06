// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Native FatFs I/O, same SDK interface as qualified SPECTRUM recording.
#include "profile_storage.hpp"
namespace neptun_indicator::native_storage {
namespace store=profile_storage;
namespace pe=profiles;
class Store {
public:
    static constexpr unsigned banks=4;
    unsigned bank()const{return bank_;}
    bool load(pe::Profile& active,pe::Entry* scratch_entries){
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        bool found=false;missing_=0;
        for(unsigned i=0;i<2;++i){
            uint32_t digest=0;
            if(read_slot(i,scratch,digest)&&(!found||scratch.revision>active.revision)){
                store::adopt(active,scratch);slot_=i;found=true;
            }
        }
        writable_=found||missing_==2;
        return found;
    }
    bool select(unsigned bank,pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||bank>=banks)return false;
        if(bank==bank_)return true;
        const auto old_bank=bank_,old_slot=slot_;const bool old_writable=writable_;
        bank_=bank;slot_=1;
        if(load(active,scratch_entries))return true;
        if(missing_==2&&!fault_){
            char name[]="PROFILE 1";name[8]=char('1'+bank);
            active.name.assign(name);active.generation=bank+1;active.revision=1;active.count=0;
            return true;
        }
        bank_=old_bank;slot_=old_slot;writable_=old_writable;return false;
    }
    bool save(const pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||!writable_)return false;
        const unsigned next=slot_^1u;
        uint32_t expected=0,actual=0;
        if(f_open(&file_,path(next),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
        const bool written=store::encode(active,&file_,write,expected)&&f_sync(&file_)==FR_OK;
        if(!close()||!written)return false;
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        if(!read_slot(next,scratch,actual)||expected!=actual||scratch.revision!=active.revision)return false;
        slot_=next;return true;
    }
private:
    FIL file_{};
    unsigned slot_{1},bank_{},missing_{};
    bool fault_{},writable_{true};
    TCHAR filename_[25]{};
    bool close(){if(f_close(&file_)==FR_OK)return true;fault_=true;return false;}
    const TCHAR* path(unsigned slot){
        if(!bank_)return reinterpret_cast<const TCHAR*>(slot?u"/NEPTUN_INDICATOR_B.NIP":u"/NEPTUN_INDICATOR_A.NIP");
        const auto* src=u"/NEPTUN_INDICATOR_2A.NIP";
        for(unsigned i=0;i<25;++i)filename_[i]=TCHAR(src[i]);
        filename_[18]=TCHAR('1'+bank_);filename_[19]=TCHAR('A'+slot);
        return filename_;
    }
    static bool read(void* ctx,uint8_t* data,size_t n){
        UINT done=0;return f_read(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    static bool write(void* ctx,const uint8_t* data,size_t n){
        UINT done=0;return f_write(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    bool read_slot(unsigned slot,pe::Profile& p,uint32_t& digest){
        if(fault_)return false;
        const auto result=f_open(&file_,path(slot),FA_READ);
        if(result!=FR_OK){if(result==FR_NO_FILE)++missing_;return false;}
        const bool valid=store::decode(p,f_size(&file_),&file_,read,digest);
        return close()&&valid;
    }
};
}
