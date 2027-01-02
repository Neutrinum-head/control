// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ff.h"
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
        for(unsigned i=0;i<=n;++i)out[i]=char(p[i]);
        return true;
    }
    // Persistent scoped directory iterator. One entry per call, including skips.
    bool scan_begin(){if(!scan_close()||!close())return false;if(f_opendir(&scan_dir_,fat_path(u"/NEPTUN/HUNTER/LOG"))!=FR_OK)return false;scan_open_=true;return true;}
    Scan scan_next(char (&out)[name_capacity]){
        if(!scan_open_||open_||f_readdir(&scan_dir_,&info_)!=FR_OK)return Scan::error;
        if(!info_.fname[0])return Scan::end;
        if((info_.fattrib&AM_DIR)||!valid_name(info_.fname,out))return Scan::skip;
        return Scan::item;
    }
    bool scan_close(){if(!scan_open_)return true;if(f_closedir(&scan_dir_)!=FR_OK)return false;scan_open_=false;return true;}
    // Enumerate only scoped regular NHJ leaves; caller may read each file.
    template<class Consumer> bool enumerate(Consumer consume){
        DIR dir{};if(f_opendir(&dir,fat_path(u"/NEPTUN/HUNTER/LOG"))!=FR_OK)return false;
        bool ok=true;char candidate[name_capacity];
        for(;;){if(f_readdir(&dir,&info_)!=FR_OK){ok=false;break;}if(!info_.fname[0])break;
            if((info_.fattrib&AM_DIR)||!valid_name(info_.fname,candidate))continue;
            if(!consume(candidate)){ok=false;break;}}
        if(f_closedir(&dir)!=FR_OK)ok=false;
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
    bool open(const char* name){
        if(!close())return false;
        TCHAR path[80];if(!make_path(name,path))return false;
        if(f_open(&file_,path,FA_READ)!=FR_OK)return false;
        open_=true;
        const auto size=f_size(&file_);if(size<240||size%48||size/48>UINT32_MAX){(void)close();return false;}frames_=uint32_t(size/48);return true;
    }
    bool close(){frames_=count_=0;if(!open_)return true;if(f_close(&file_)!=FR_OK)return false;open_=false;return true;}
    // Both operations restricted to a single existing regular NHJ in LOG.
    // f_rename refuses an existing destination; never emulate overwrite.
    bool rename_log(const char* old_name,const char* new_name){
        if(!close())return false;
        TCHAR a[80],b[80];if(!make_path(old_name,a)||!make_path(new_name,b)||!regular(a))return false;
        if(!std::strcmp(old_name,new_name))return true;
        if(f_stat(b,&info_)!=FR_NO_FILE)return false;
        return f_rename(a,b)==FR_OK;
    }
    bool delete_log(const char* name){if(!close())return false;
        TCHAR a[80];return make_path(name,a)&&regular(a)&&f_unlink(a)==FR_OK;}
    uint32_t frames()const{return frames_;}
    bool read_at(uint32_t i,hm::ArchiveFrame& out){
        if(!open_||i>=frames_)return false;
        if(!count_||i<first_||i-first_>=count_){count_=0;first_=i-i%32u;const unsigned n=frames_-first_<32?frames_-first_:32;const FSIZE_t pos=FSIZE_t(first_)*48;
            if(f_lseek(&file_,pos)!=FR_OK||f_tell(&file_)!=pos)return false;
            UINT got=0;
            if(f_read(&file_,cache_,n*48u,&got)!=FR_OK||got!=n*48u)return false;
            count_=n;}
        out=cache_[i-first_];return true;
    }
private:
    bool regular(const TCHAR* path){return f_stat(path,&info_)==FR_OK&&!(info_.fattrib&AM_DIR);}
    static bool make_path(const char* name,TCHAR (&path)[80]){
        TCHAR leaf[name_capacity];unsigned n=0;while(n<name_capacity&&name[n]){leaf[n]=TCHAR(static_cast<unsigned char>(name[n]));++n;}
        if(n==name_capacity)return false;
        leaf[n]=0;char checked[name_capacity];if(!valid_name(leaf,checked))return false;
        const char16_t* dir=u"/NEPTUN/HUNTER/LOG/";unsigned i=0;while(dir[i]){path[i]=TCHAR(dir[i]);++i;}
        if(i+n>=80)return false;
        for(unsigned j=0;j<=n;++j)path[i+j]=leaf[j];
        return true;
    }
    static const TCHAR* fat_path(const char16_t* p){return reinterpret_cast<const TCHAR*>(p);}
    FIL file_{};FILINFO info_{};hm::ArchiveFrame cache_[32]{};uint32_t frames_=0,first_=0,count_=0;bool open_=false;DIR scan_dir_{};bool scan_open_=false;
};
}
