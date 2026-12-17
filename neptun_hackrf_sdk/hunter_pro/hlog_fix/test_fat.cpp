#include "hlog_fat_source.hpp"
#include <cassert>
#include <cstring>
#include <vector>
#include <fstream>
#include <iterator>
#include <string>
#include <iostream>
using namespace ui::external_app::neptun_ui_lab;
std::vector<char> data;bool fail_read=false,short_read=false,fail_seek=false,fail_dir=false,fail_close=false;unsigned opens=0,reads=0;std::string opened;
std::string ascii(const TCHAR* p){std::string s;while(*p)s+=char(*p++);return s;}
FRESULT f_opendir(DIR* d,const TCHAR* p){assert(ascii(p)=="/NEPTUN/HUNTER/LOG");d->i=0;return FR_OK;}
FRESULT f_readdir(DIR* d,FILINFO* f){if(fail_dir)return FR_DISK_ERR;const char* names[]={"HUNTER_20261212_140833_00.nhj","HUNTER_dir.nhj","HUNTER_x.tmp","other.nhj","HUNTER_RTC_INVALID_00.NHJ","HUNTER_../escape.nhj",""};unsigned i=d->i++;assert(i<7);f->fattrib=i==1?AM_DIR:0;for(unsigned k=0;k<=strlen(names[i]);++k)f->fname[k]=names[i][k];return FR_OK;}
FRESULT f_closedir(DIR*){return FR_OK;}
FRESULT f_open(FIL* f,const TCHAR* p,BYTE mode){assert(mode==FA_READ);opened=ascii(p);++opens;f->size=data.size();f->pos=0;return FR_OK;}
FRESULT f_close(FIL*){return fail_close?FR_DISK_ERR:FR_OK;}
FRESULT f_lseek(FIL* f,FSIZE_t p){if(fail_seek)return FR_DISK_ERR;assert(p<=f->size);f->pos=p;return FR_OK;}
FRESULT f_read(FIL* f,void* p,UINT n,UINT* got){++reads;if(fail_read)return FR_DISK_ERR;assert(f->pos+n<=data.size());*got=short_read?n-1:n;memcpy(p,data.data()+f->pos,*got);f->pos+=*got;return FR_OK;}
int main(int argc,char** argv){assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());HlogSource s;char name[48]{};assert(s.find(0,name)==HlogSource::Find::ok&&std::string(name)=="HUNTER_20261212_140833_00.nhj");assert(s.find(1,name)==HlogSource::Find::ok&&std::string(name)=="HUNTER_RTC_INVALID_00.NHJ");assert(s.find(2,name)==HlogSource::Find::end&&std::string(name)=="HUNTER_RTC_INVALID_00.NHJ");fail_dir=true;assert(s.find(0,name)==HlogSource::Find::error);fail_dir=false;assert(!s.open("HUNTER_../escape.nhj")&&opens==0);assert(s.open(name)&&opened=="/NEPTUN/HUNTER/LOG/HUNTER_RTC_INVALID_00.NHJ");hm::HlogReader<HlogSource> r;assert(r.open(s)&&r.info().observations==129);hm::HlogPage page;assert(r.page(s,0,page)&&page.count==8);unsigned old=reads;assert(r.page(s,8,page)&&reads==old);hm::ArchiveFrame f;fail_seek=true;assert(!s.read_at(64,f));fail_seek=false;fail_read=true;assert(!s.read_at(64,f));fail_read=false;short_read=true;assert(!s.read_at(64,f));short_read=false;assert(s.read_at(64,f));fail_close=true;assert(!s.open(name)&&opens==1);fail_close=false;assert(s.close()&&!s.read_at(0,f));data.pop_back();assert(!s.open(name));std::cout<<"HLOG FAT READONLY PASS: filtering, directory end/error, bounds, actual NHJ parser 129 observations, cache, short-read/seek/close faults\n";}
