// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Native FatFs I/O, same SDK interface as qualified SPECTRUM recording.
#include "profile_storage.hpp"
namespace neptun_indicator::native_storage {
namespace store=profile_storage;
namespace pe=profiles;
struct General {
    uint8_t lna{16},vga{16},amp{},rate{},dc{},average{};
    uint16_t settle_ms{20},external_att_tenths{};
    uint8_t reference{},bank{},volume{50};
#if defined(__ARM_ARCH_6M__)
    struct DefaultTag {};
    constexpr explicit General(DefaultTag) {}
    __attribute__((noipa)) General();
#endif
};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.general_defaults"),used))
static constexpr General general_template{General::DefaultTag{}};
static __attribute__((noipa)) const General& general_defaults(){return general_template;}
inline __attribute__((noipa)) General::General():General(general_defaults()){}
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool valid_general(const General& g){
    return g.lna<=40&&g.lna%8==0&&g.vga<=62&&g.vga%2==0&&g.amp<=1&&
        g.rate<=2&&g.dc<=2&&g.average<=3&&g.settle_ms>=5&&g.settle_ms<=200&&
        g.external_att_tenths<=1000&&g.reference<=1&&g.bank<10&&g.volume<=99;
}
constexpr unsigned channel_slots=6;
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void set_default_range(pe::Entry& e,int64_t start,int64_t stop){
    e.settings.range.start=start;e.settings.range.stop=stop;
}
// Keep legacy profiles with >6 channels intact; caller must not overwrite them.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool fill_slots(pe::Profile& p,const General& g){
    if(p.count>channel_slots||p.capacity<channel_slots||!valid_general(g))return false;
    while(p.count<channel_slots){
        const size_t j=p.count;uint32_t id=1;
        for(;;++id){
            bool used=false;
            for(size_t i=0;i<j;++i)if(p.entries[i].settings.id==id){used=true;break;}
            if(!used)break;
        }
        auto& e=p.entries[j];e=pe::Entry{};
        char name[]="CH 1";name[3]=char('1'+j);e.name.assign(name);
        e.settings.profile_generation=p.generation;e.settings.id=id;e.settings.max_age_us=1000000;
        set_default_range(e,99900000,100100000);
        e.lna=g.lna;e.vga=g.vga;e.amp=g.amp!=0;e.rf.rate=g.rate;
        e.rf.dc=g.dc;e.rf.average=g.average;e.settle_ms=g.settle_ms;
        ++p.count;
    }
    return true;
}
// NIG1 wire bytes unchanged: 24-byte payload + 4-byte checksum.
constexpr size_t general_bytes=28;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static_assert(std::is_standard_layout<General>::value&&offsetof(General,lna)==0&&
    offsetof(General,vga)==1&&offsetof(General,amp)==2&&offsetof(General,rate)==3&&
    offsetof(General,dc)==4&&offsetof(General,average)==5&&offsetof(General,settle_ms)==6&&
    offsetof(General,external_att_tenths)==8&&offsetof(General,reference)==10&&
    offsetof(General,bank)==11&&offsetof(General,volume)==12,"NIG1 contiguous field bytes");
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void encode_general(uint8_t (&b)[general_bytes],const General& g,uint32_t rev){
    b[0]='N';b[1]='I';b[2]='G';b[3]=1;private_codec::put32(b+4,rev);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    std::memcpy(b+8,&g,13);
#else
    b[8]=g.lna;b[9]=g.vga;b[10]=g.amp;b[11]=g.rate;b[12]=g.dc;b[13]=g.average;
    b[14]=uint8_t(g.settle_ms);b[15]=uint8_t(g.settle_ms>>8);
    b[16]=uint8_t(g.external_att_tenths);b[17]=uint8_t(g.external_att_tenths>>8);
    b[18]=g.reference;b[19]=g.bank;b[20]=g.volume;
#endif
    b[21]=b[22]=b[23]=0;
    private_codec::put32(b+24,private_codec::checksum(b,24));
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool decode_general(const uint8_t (&b)[general_bytes],General& g,uint32_t& rev){
    if(b[0]!='N'||b[1]!='I'||b[2]!='G'||b[3]!=1||b[21]||b[22]||b[23]||
       private_codec::get32(b+24)!=private_codec::checksum(b,24))return false;
    rev=private_codec::get32(b+4);if(!rev)return false;
    General t{};
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Copy only fields, not the tail padding or any object header.
    std::memcpy(reinterpret_cast<uint8_t*>(&t),b+8,13);
#else
    t.lna=b[8];t.vga=b[9];t.amp=b[10];t.rate=b[11];t.dc=b[12];t.average=b[13];
    t.settle_ms=uint16_t(b[14]|uint16_t(b[15])<<8);
    t.external_att_tenths=uint16_t(b[16]|uint16_t(b[17])<<8);
    t.reference=b[18];t.bank=b[19];t.volume=b[20];
#endif
    if(!valid_general(t))return false;
    g=t;return true;
}
class Store {
public:
    static constexpr unsigned banks=10;
    Store(){fault_=!directory(u"/NEPTUN")||!directory(u"/NEPTUN/INDICATOR")||!directory(u"/NEPTUN/INDICATOR/PROFILES");}
    unsigned bank()const{return bank_;}
    bool recovery_pending()const{return recovery_||fault_;}
    bool load_general(General& g){
        unsigned missing=0;
        if(load_general_pair(g,false,missing)){general_writable_=true;return true;}
        const unsigned vacant=missing;
        if(!fault_&&load_general_pair(g,true,missing)){
            general_writable_=vacant!=0;general_slot_=(vacant&1)?1:0;
            if(!general_writable_||!save_general(g))recovery_=true;
            return true;
        }
        general_slot_=1;general_writable_=vacant==3&&missing==3&&!fault_;
        return false;
    }
    __attribute__((noipa)) bool load_general_pair(General& g,bool legacy,unsigned& missing){
        bool found=false;missing=0;
        for(unsigned slot=0;slot<2;++slot){
            General t{};uint32_t rev=0;uint8_t b[general_bytes];
            if(read_general(slot,b,missing,legacy)&&decode_general(b,t,rev)&&(!found||rev>general_revision_)){
                g=t;general_revision_=rev;general_slot_=slot;found=true;
            }
        }
        return found;
    }
    bool save_general(const General& g){
        if(fault_||!general_writable_||!valid_general(g)||general_revision_==UINT32_MAX)return false;
        const unsigned slot=general_slot_^1u;const uint32_t rev=general_revision_+1;
        uint8_t b[general_bytes],verify[general_bytes];encode_general(b,g,rev);
        if(!open_write(general_path(slot)))return false;
        if(!finish_write(write(&file_,b,sizeof b)))return false;
        unsigned missing=0;
        if(!read_general(slot,verify,missing,false)||std::memcmp(b,verify,sizeof b))return false;
        general_revision_=rev;general_slot_=slot;return true;
    }
    bool load(pe::Profile& active,pe::Entry* scratch_entries){
        if(load_pair(active,scratch_entries,false)){writable_=true;return true;}
        const unsigned vacant=missing_;
        if(!fault_&&load_pair(active,scratch_entries,true)){
            writable_=vacant!=0;slot_=(vacant&1)?1:0;
            if(!writable_||!save(active,scratch_entries))recovery_=true;
            return true;
        }
        slot_=1;writable_=vacant==3&&missing_==3&&!fault_;
        missing_=writable_?3:0;return false;
    }
    __attribute__((noipa)) bool load_pair(pe::Profile& active,pe::Entry* scratch_entries,bool legacy){
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        bool found=false;missing_=0;
        for(unsigned i=0;i<2;++i){
            uint32_t digest=0;
            if(read_slot(i,scratch,digest,legacy)&&(!found||scratch.revision>active.revision)){
                store::adopt(active,scratch);slot_=i;found=true;
            }
        }
        return found;
    }
    bool select(unsigned bank,pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||bank>=banks)return false;
        if(bank==bank_)return true;
        const auto old_bank=bank_,old_slot=slot_;const bool old_writable=writable_;
        bank_=bank;slot_=1;
        if(load(active,scratch_entries))return true;
        if(missing_==3&&!fault_){
            char name[]="PROFILE 10";if(bank<9){name[8]=char('1'+bank);name[9]=0;}
            active.name.assign(name);active.generation=bank+1;active.revision=1;active.count=0;
            return true;
        }
        bank_=old_bank;slot_=old_slot;writable_=old_writable;return false;
    }
    bool save(const pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||!writable_)return false;
        const unsigned next=slot_^1u;
        uint32_t expected=0,actual=0;
        if(!open_write(path(next)))return false;
        if(!finish_write(store::encode(active,&file_,write,expected)))return false;
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        if(!read_slot(next,scratch,actual,false)||expected!=actual||scratch.revision!=active.revision)return false;
        slot_=next;return true;
    }
private:
    FIL file_{};
    unsigned slot_{1},bank_{},missing_{};
    bool fault_{},writable_{true},recovery_{};
    TCHAR filename_[40]{};
    unsigned general_slot_{1};uint32_t general_revision_{};
    bool general_writable_{};
    static bool directory(const char16_t* path){
        const auto result=f_mkdir(reinterpret_cast<const TCHAR*>(path));
        return result==FR_OK||result==FR_EXIST;
    }
    // FatFs consumes the name synchronously in f_open. Reuse the existing
    // filename buffer and one copy routine; only the A/B character differs.
    __attribute__((noipa)) void copy_path(const char16_t* src){
        unsigned i=0;
        do {filename_[i]=TCHAR(src[i]);} while(src[i++]!=0);
    }
    __attribute__((noipa)) const TCHAR* general_path(unsigned slot,bool legacy=false){
        if(legacy){
            copy_path(u"/NEPTUN_INDICATOR_CFG_A.BIN");
            filename_[22]=TCHAR('A'+slot);
        }else{
            copy_path(u"/NEPTUN/INDICATOR/GENERAL_A.BIN");
            filename_[26]=TCHAR('A'+slot);
        }
        return filename_;
    }
    __attribute__((noipa)) bool read_general(unsigned slot,uint8_t (&b)[general_bytes],unsigned& missing,bool legacy){
        if(!open_read(general_path(slot,legacy),missing,slot))return false;
        const bool ok=f_size(&file_)==sizeof b&&read(&file_,b,sizeof b);
        return close()&&ok;
    }
    __attribute__((noipa)) bool close(){if(f_close(&file_)==FR_OK)return true;fault_=true;return false;}
    __attribute__((noipa)) bool open_read(const TCHAR* filename,unsigned& missing,unsigned slot){
        if(fault_)return false;
        const auto result=f_open(&file_,filename,FA_READ);
        if(result==FR_NO_FILE)missing|=1u<<slot;
        else if(result!=FR_OK)fault_=true;
        return result==FR_OK;
    }
    __attribute__((noipa)) bool open_write(const TCHAR* filename){
        return !fault_&&f_open(&file_,filename,FA_WRITE|FA_CREATE_ALWAYS)==FR_OK;
    }
    __attribute__((noipa)) bool finish_write(bool written){
        const bool synced=written&&f_sync(&file_)==FR_OK;
        return close()&&synced;
    }
    __attribute__((noipa)) const TCHAR* path(unsigned slot,bool legacy=false){
        if(!legacy){
            copy_path(u"/NEPTUN/INDICATOR/PROFILES/P01_A.NIP");
            filename_[28]=TCHAR(bank_==9?'1':'0');
            filename_[29]=TCHAR(bank_==9?'0':'1'+bank_);
            filename_[31]=TCHAR('A'+slot);
            return filename_;
        }
        if(!bank_){
            copy_path(u"/NEPTUN_INDICATOR_A.NIP");
            filename_[18]=TCHAR('A'+slot);
            return filename_;
        }
        copy_path(u"/NEPTUN_INDICATOR_2A.NIP");
        filename_[18]=TCHAR(bank_==9?'A':'1'+bank_);filename_[19]=TCHAR('A'+slot);
        return filename_;
    }
    static bool read(void* ctx,uint8_t* data,size_t n){
        UINT done=0;return f_read(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    static bool write(void* ctx,const uint8_t* data,size_t n){
        UINT done=0;return f_write(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    bool read_slot(unsigned slot,pe::Profile& p,uint32_t& digest,bool legacy){
        if(!open_read(path(slot,legacy),missing_,slot))return false;
        const bool valid=store::decode(p,f_size(&file_),&file_,read,digest);
        return close()&&valid;
    }
};
}
