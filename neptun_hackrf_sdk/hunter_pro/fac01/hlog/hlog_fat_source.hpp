// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ff.h"
#include "selection.hpp"
#include "hlog_reader.hpp"
#include <cstring>
namespace ui::external_app::neptun_ui_lab {
namespace hm=hunter_pro::p03;
class HlogSource {
public:
    static constexpr unsigned name_capacity=48,list_capacity=9;
    struct Name{char text[name_capacity]{};};
    enum class Find:uint8_t {ok,end,error};
    enum class Scan:uint8_t {item,skip,end,error};
    HlogSource()=default; HlogSource(const HlogSource&)=delete;HlogSource& operator=(const HlogSource&)=delete;
    ~HlogSource(){(void)close();(void)scan_close();}
    static_assert(sizeof(TCHAR)==2,"UTF16 FatFs");
    static bool valid_name(const TCHAR* p,char* out){
        unsigned n=0;while(n<name_capacity&&p[n]){const auto c=p[n];if(!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='-'||c=='.'))return false;++n;}
        if(n<12||n==name_capacity)return false;
        const char* prefix="HUNTER_";for(unsigned i=0;i<7;++i)if((p[i]|32)!=(prefix[i]|32))return false;
        if(p[n-4]!='.'||(p[n-3]|32)!='n'||(p[n-2]|32)!='h'||(p[n-1]|32)!='j')return false;
        if(out){for(unsigned i=0;i<=n;++i)out[i]=char(p[i]);}
        return true;
    }
    // Persistent scoped directory iterator. One entry per call, including skips.
    bool scan_begin(unsigned list=0){if(!scan_close()||!close())return false;if(f_opendir(&scan_dir_,fat_path(list==2?u"/NEPTUN/HUNTER/TRASH":list?u"/NEPTUN/HUNTER/PICKS":u"/NEPTUN/HUNTER/LOG"))!=FR_OK)return false;scan_open_=true;return true;}
    Scan scan_next(char (&out)[name_capacity],bool marked=false){
        if(!scan_open_||open_||f_readdir(&scan_dir_,&info_)!=FR_OK)return Scan::error;
        if(!info_.fname[0])return Scan::end;
        // LOG draft entries have an odd marker prefix 1/3/5/7. Enumerate
        // them once, without a full PICKS traversal for each archive member.
        const unsigned c=info_.fname[0];
        if(marked&&(!(c&1)||c<'1'||c>'7'))return Scan::skip;
        if((info_.fattrib&AM_DIR)||!valid_name(info_.fname+marked,out))return Scan::skip;
        return Scan::item;
    }
    bool scan_close(){if(!scan_open_)return true;if(f_closedir(&scan_dir_)!=FR_OK)return false;scan_open_=false;return true;}
    // Enumerate only scoped regular NHJ leaves; caller may read each file.
    template<class Consumer> bool enumerate(Consumer consume,unsigned list=0){
        if(!scan_begin(list))return false;
        bool ok=true;char candidate[name_capacity];
        for(;;){const auto result=scan_next(candidate,list==1);if(result==Scan::skip)continue;if(result==Scan::end)break;
            if(result==Scan::error||!consume(candidate)){ok=false;break;}}
        if(!scan_close())ok=false;
        return ok;
    }
    // One directory traversal fills a viewport and counts matching entries.
    bool list(uint32_t first,Name (&rows)[list_capacity],unsigned& used,uint32_t& total,const char* target=nullptr,uint32_t* found=nullptr){
        used=0;total=0;if(found)*found=UINT32_MAX;DIR dir{};if(f_opendir(&dir,fat_path(u"/NEPTUN/HUNTER/LOG"))!=FR_OK)return false;
        bool ok=true;char candidate[name_capacity];
        for(;;){if(f_readdir(&dir,&info_)!=FR_OK){ok=false;break;}if(!info_.fname[0])break;
            if((info_.fattrib&AM_DIR)||!valid_name(info_.fname,candidate))continue;
            if(target&&found&&!std::strcmp(candidate,target))*found=total;
            if(total>=first&&used<list_capacity){std::strcpy(rows[used++].text,candidate);}if(total==UINT32_MAX){ok=false;break;}++total;}
        if(f_closedir(&dir)!=FR_OK)ok=false;
        if(!ok){used=0;total=0;}return ok;
    }
    Find find(uint32_t index,char* out){ // retained F1 contract and regression
        DIR dir{};if(f_opendir(&dir,fat_path(u"/NEPTUN/HUNTER/LOG"))!=FR_OK)return Find::error;
        Find result=Find::end;char candidate[name_capacity];
        for(;;){if(f_readdir(&dir,&info_)!=FR_OK){result=Find::error;break;}if(!info_.fname[0])break;
            if((info_.fattrib&AM_DIR)||!valid_name(info_.fname,candidate))continue;
            if(index--==0){result=Find::ok;break;}}
        if(f_closedir(&dir)!=FR_OK)return Find::error;
        if(result==Find::ok)std::strcpy(out,candidate);
        return result;
    }
    bool open(const char* name,bool trash=false){
        if(!close())return false;
        TCHAR path[80];if(!make_path(name,path,trash))return false;
        if(f_open(&file_,path,FA_READ)!=FR_OK)return false;
        open_=true;
        const auto size=f_size(&file_);if(size<192||size%48||size/48>UINT32_MAX){(void)close();return false;}frames_=uint32_t(size/48);return true;
    }
    bool close(){frames_=count_=0;if(!open_)return true;if(f_close(&file_)!=FR_OK)return false;open_=false;return true;}
    // REN is restricted to one existing regular NHJ in LOG.
    // f_rename refuses an existing destination; never emulate overwrite.
    bool rename_log(const char* old_name,const char* new_name){
        if(!close())return false;
        TCHAR a[80],b[80];if(!make_path(old_name,a)||!make_path(new_name,b)||!regular(a))return false;
        if(!std::strcmp(old_name,new_name))return true;
        fac::Entry other{};
        if(f_stat(b,&info_)!=FR_NO_FILE||!absent(new_name,true)||find_tag(other,new_name)!=0)return false;
        fac::Entry e{};
        if(!tag(old_name,e)||e.flags>=8||!matches(e,false))return false;
        TCHAR old_tag[80],new_tag[80];
        fac::marker_path(old_tag,e.flags,old_name);fac::marker_path(new_tag,e.flags,new_name);
        if(f_stat(new_tag,&info_)!=FR_NO_FILE||f_rename(old_tag,new_tag)!=FR_OK)return false;
        if(f_rename(a,b)==FR_OK)return true;
        (void)f_rename(new_tag,old_tag);return false;
    }
    // The only irreversible operation. Check the selected TRASH identity again.
    bool purge(const fac::Entry& e){
        TCHAR p[80];
        if((e.flags&25u)!=17u||!matches(e,true)||!absent(e.name,false)||
           !make_path(e.name,p,true)||!regular(p)||f_unlink(p)!=FR_OK)return false;
        fac::marker_path(p,e.flags,e.name);return f_unlink(p)==FR_OK;
    }
    uint32_t frames()const{return frames_;}
    bool read_at(uint32_t i,hm::ArchiveFrame& out){
        if(!open_||i>=frames_)return false;
        if(!count_||i<first_||i-first_>=count_){count_=0;first_=i-i%32u;const unsigned n=frames_-first_<32?frames_-first_:32;const FSIZE_t pos=FSIZE_t(first_)*48;
            if(f_lseek(&file_,pos)!=FR_OK||f_tell(&file_)!=pos)return false;
            UINT got=0;
            if(f_read(&file_,cache_,n*48u,&got)!=FR_OK||got!=n*48u)return false;
            count_=n;}
        std::memcpy(out.bytes,cache_+48u*(i-first_),48);return true;
    }
    // Only borrow file_ when no NHJ is open. Keep directory iterator independent.
    fac::Selection picks{};
    bool scope(unsigned& mode){
        unsigned hits=0;
        for(unsigned i=0;i<6;++i){
            TCHAR path[80];fac::marker_path(path,i,"SCOPE");
            const auto rc=f_stat(path,&info_);
            if(rc==FR_OK){mode=i;++hits;}
            else if(rc!=FR_NO_FILE)return false;
        }
        return hits==1;
    }
    bool publish(unsigned from,unsigned to){
        fac::Entry e{};e.flags=from;std::strcpy(e.name,"SCOPE");
        return flag(e,to);
    }
    bool flag(const fac::Entry& e,unsigned to){
        TCHAR a[80],b[80];fac::marker_path(a,e.flags,e.name);fac::marker_path(b,to,e.name);
        return regular(a)&&f_stat(b,&info_)==FR_NO_FILE&&f_rename(a,b)==FR_OK&&
            regular(b)&&f_stat(a,&info_)==FR_NO_FILE;
    }
    static unsigned folded(unsigned c){return c>='a'&&c<='z'?c-32:c;}
    static bool same_leaf(const char* a,const char* b){
        while(*a&&folded(*a)==folded(*b)){++a;++b;}
        return !*a&&!*b;
    }
    bool tag(const char* name,fac::Entry& e){
        return find_tag(e,name)==1;
    }
    int next_tag(fac::Entry& e){return find_tag(e,nullptr);}
    // One enumeration also detects ambiguous prefixes. Do not rely on FAT
    // iteration order after a rename or leave a directory open during writes.
    int find_tag(fac::Entry& e,const char* wanted){
        DIR dir{};
        if(!close()||f_opendir(&dir,fat_path(u"/NEPTUN/HUNTER/PICKS"))!=FR_OK)return -1;
        char key[name_capacity]{},leaf[name_capacity];
        unsigned hits=0;
        bool ok=true;
        for(;;){
            if(f_readdir(&dir,&info_)!=FR_OK){ok=false;break;}
            if(!info_.fname[0])break;
            if((info_.fattrib&AM_DIR)||!valid_name(info_.fname+1,leaf))continue;
            if(wanted?!same_leaf(leaf,wanted):std::strcmp(leaf,e.name)<=0)continue;
            if(key[0]&&same_leaf(leaf,key)){++hits;continue;}
            if(key[0]&&std::strcmp(leaf,key)>0)continue;
            const unsigned c=folded(info_.fname[0]);
            if(c>='0'&&c<='9')e.flags=c-'0';
            else if(c>='A'&&c<='V')e.flags=c-'A'+10;
            else {ok=false;break;}
            std::strcpy(key,leaf);hits=1;
        }
        if(f_closedir(&dir)!=FR_OK||!ok||hits>1)return -1;
        if(!hits)return 0;
        std::strcpy(e.name,key);
        TCHAR path[80];fac::marker_path(path,e.flags,key);
        if(f_open(&file_,path,FA_READ)!=FR_OK)return -1;
        open_=true;
        uint32_t words[3];UINT n=0;
        ok=f_size(&file_)==12&&f_read(&file_,words,12,&n)==FR_OK&&n==12;
        if(!close()||!ok||words[2]!=hm::ArchiveEntry::crc(reinterpret_cast<uint8_t*>(words),8))return -1;
        e.frames=words[0];e.hash=words[1];return 1;
    }
    bool identify(const char* name,bool trash,fac::Entry& out){
        if(!open(name,trash))return false;
        std::strcpy(out.name,name);out.frames=frames_;out.hash=fac::seed;
        for(unsigned i=0;i<frames_;++i){
            hm::ArchiveFrame f{};
            if(!read_at(i,f)){(void)close();return false;}
            out.hash=fac::fingerprint(out.hash,f.bytes,48);
        }
        return close();
    }
    bool matches(const fac::Entry& e,bool trash){
        fac::Entry v{};return identify(e.name,trash,v)&&e.frames==v.frames&&e.hash==v.hash;
    }
    bool absent(const char* name,bool trash){
        TCHAR p[80];if(!make_path(name,p,trash))return false;
        const auto result=f_stat(p,&info_);
        return result==FR_NO_FILE;
    }
    bool move(const char* name,bool restore){
        if(!close()||!scan_close())return false;
        TCHAR from[80],to[80];
        return make_path(name,from,restore)&&make_path(name,to,!restore)&&regular(from)&&
               f_stat(to,&info_)==FR_NO_FILE&&f_rename(from,to)==FR_OK;
    }
private:
    bool regular(const TCHAR* path){return f_stat(path,&info_)==FR_OK&&!(info_.fattrib&AM_DIR);}
    static bool make_path(const char* name,TCHAR (&path)[80],bool trash=false){
        // Build the path in-place, validating the same UTF-16 leaf as the scanner.
        const char16_t* dir=trash?u"/NEPTUN/HUNTER/TRASH/":u"/NEPTUN/HUNTER/LOG/";
        unsigned i=0;while(dir[i]){path[i]=TCHAR(dir[i]);++i;}
        static_assert(21+name_capacity<=80,"path fits");
        TCHAR* leaf=path+i;
        for(unsigned n=0;n<name_capacity;++n){
            leaf[n]=TCHAR(static_cast<unsigned char>(name[n]));
            if(!leaf[n])return valid_name(leaf,nullptr);
        }
        return false;
    }
    static const TCHAR* fat_path(const char16_t* p){return reinterpret_cast<const TCHAR*>(p);}
    uint32_t frames_=0,first_=0,count_=0;bool open_=false,scan_open_=false;
    // FatFs initializes these on successful open/stat/opendir. Closed
    // handles are never inspected. Class-type HOST mocks still construct.
    FIL file_;FILINFO info_;DIR scan_dir_;alignas(hm::ArchiveFrame) uint8_t cache_[32u*48u];
};
}
