#include "hlog_fat_source.hpp"
#include "hlog_browser.hpp"
#include <cassert>
#include <vector>
#include <fstream>
#include <iostream>
#include <cstring>
#include <string>
#include <algorithm>
using namespace ui::external_app::neptun_ui_lab;
struct Entry{std::string name;bool dir=false;};
std::vector<Entry> entries;std::vector<char> data;bool open_flag=false,fail_read=false,short_read=false,fail_seek=false,fail_dir=false,fail_close=false,fail_stat=false,fail_write=false;unsigned reads=0,renames=0,deletes=0,dirs=0;
std::string ascii(const TCHAR* p){std::string s;while(*p)s+=char(*p++);return s;}
std::string leaf(const TCHAR* p){const std::string s=ascii(p);const std::string prefix="/NEPTUN/HUNTER/LOG/";assert(s.compare(0,prefix.size(),prefix)==0);return s.substr(prefix.size());}
auto lookup(const std::string& name){return std::find_if(entries.begin(),entries.end(),[&](const Entry& e){return e.name==name;});}
FRESULT f_opendir(DIR* d,const TCHAR* p){assert(ascii(p)=="/NEPTUN/HUNTER/LOG");++dirs;d->i=0;return FR_OK;}
FRESULT f_readdir(DIR* d,FILINFO* f){if(fail_dir)return FR_DISK_ERR;if(d->i>=entries.size()){f->fname[0]=0;return FR_OK;}const auto& e=entries[d->i++];f->fattrib=e.dir?AM_DIR:0;for(unsigned i=0;i<=e.name.size();++i)f->fname[i]=e.name.c_str()[i];return FR_OK;}
FRESULT f_closedir(DIR*){return FR_OK;}
FRESULT f_open(FIL* f,const TCHAR* p,BYTE mode){assert(mode==FA_READ&&!open_flag);auto it=lookup(leaf(p));if(it==entries.end()||it->dir)return FR_NO_FILE;open_flag=true;f->size=data.size();f->pos=0;return FR_OK;}
FRESULT f_close(FIL*){if(fail_close)return FR_DISK_ERR;open_flag=false;return FR_OK;}
FRESULT f_lseek(FIL* f,FSIZE_t p){if(fail_seek)return FR_DISK_ERR;assert(open_flag&&p<=f->size);f->pos=p;return FR_OK;}
FRESULT f_read(FIL* f,void* p,UINT n,UINT* got){++reads;if(fail_read)return FR_DISK_ERR;assert(open_flag&&f->pos+n<=data.size());*got=short_read?n-1:n;memcpy(p,data.data()+f->pos,*got);f->pos+=*got;return FR_OK;}
FRESULT f_stat(const TCHAR* p,FILINFO* f){if(fail_stat)return FR_DISK_ERR;auto it=lookup(leaf(p));if(it==entries.end())return FR_NO_FILE;f->fattrib=it->dir?AM_DIR:0;return FR_OK;}
FRESULT f_rename(const TCHAR* a,const TCHAR* b){assert(!open_flag);++renames;if(fail_write)return FR_DENIED;auto old=lookup(leaf(a));if(old==entries.end())return FR_NO_FILE;if(lookup(leaf(b))!=entries.end())return FR_EXIST;Entry e=*old;e.name=leaf(b);entries.erase(old);entries.push_back(e);return FR_OK;}
FRESULT f_unlink(const TCHAR* p){assert(!open_flag);++deletes;if(fail_write)return FR_DENIED;auto it=lookup(leaf(p));if(it==entries.end())return FR_NO_FILE;entries.erase(it);return FR_OK;}
int main(int argc,char** argv){
    assert(argc>=2);for(unsigned i=0;i<23;++i)entries.push_back({"HUNTER_test"+std::to_string(i)+".nhj"});entries.push_back({"HUNTER_dir.nhj",true});entries.push_back({"OTHER.nhj"});entries.push_back({"HUNTER_../escape.nhj"});
    HlogSource s;HlogSource::Name names[9]{};unsigned used=0;uint32_t total=0,found=0;
    assert(s.list(0,names,used,total)&&total==23&&used==9&&std::string(names[0].text)=="HUNTER_test0.nhj");
    assert(s.list(18,names,used,total,"HUNTER_test19.nhj",&found)&&total==23&&used==5&&found==19);
    assert(s.list(24,names,used,total)&&total==23&&used==0);fail_dir=true;assert(!s.list(0,names,used,total)&&!total&&!used);fail_dir=false;
    uint64_t count=0;
    for(int a=1;a<argc;++a){std::ifstream in(argv[a],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
        assert(s.open("HUNTER_test0.nhj"));HlogPreview preview;unsigned before=reads;assert(preview.read(s)&&reads-before<=2);assert(s.close());
        assert(s.open("HUNTER_test0.nhj"));HlogViewport<HlogSource> v;assert(v.open(s)&&v.valid());assert(v.info().observations==preview.observations);
        std::vector<uint32_t> expected;for(unsigned i=0;i<data.size()/48;++i)if(uint8_t(data[i*48])==2)expected.push_back(i);
        assert(v.info().observations==expected.size());assert(v.count()==std::min<size_t>(11,expected.size()));
        for(unsigned i=0;i<expected.size();++i){assert(v.selected().ordinal==i+1&&v.selected().physical==expected[i]);for(unsigned j=0;j<v.count();++j){assert(v.row(j).ordinal==v.first()+j);assert(v.row(j).physical==expected[v.first()+j-1]);}unsigned r=reads;bool cached=i+1<expected.size()&&i+2-v.first()<v.count();assert(v.move(s,1));if(cached)assert(r==reads);}
        for(unsigned i=expected.size();i>0;--i){assert(v.selected().ordinal==i&&v.selected().physical==expected[i-1]);assert(v.move(s,-1));}
        assert(v.selected().ordinal==(expected.empty()?0:1));assert(s.close());count+=expected.size();
        assert(s.open("HUNTER_test0.nhj"));fail_seek=true;hm::ArchiveFrame f;assert(!s.read_at(0,f));fail_seek=false;fail_read=true;assert(!s.read_at(0,f));fail_read=false;short_read=true;assert(!s.read_at(0,f));short_read=false;assert(s.read_at(0,f));assert(s.close());
        data[49]^=1;assert(s.open("HUNTER_test0.nhj"));assert(!v.open(s));assert(s.close());data[49]^=1;
        data.resize(data.size()-48);assert(!s.open("HUNTER_test0.nhj")||!v.open(s));assert(s.close());
        std::cout<<argv[a]<<" PASS observations="<<expected.size()<<"\n";
    }
    // Mutations only after successful close, never overwrite, never directory/traversal.
    data.resize(240);assert(s.open("HUNTER_test0.nhj"));fail_close=true;assert(!s.rename_log("HUNTER_test0.nhj","HUNTER_new.nhj")&&!renames);assert(!s.delete_log("HUNTER_test0.nhj")&&!deletes);fail_close=false;assert(s.close());
    assert(!s.rename_log("HUNTER_test0.nhj","HUNTER_test1.nhj")&&!renames);assert(!s.rename_log("HUNTER_test0.nhj","HUNTER_../new.nhj")&&!renames);assert(!s.delete_log("HUNTER_dir.nhj")&&!deletes);assert(!s.delete_log("OTHER.nhj")&&!deletes);fail_stat=true;assert(!s.delete_log("HUNTER_test0.nhj")&&!deletes);fail_stat=false;
    assert(s.rename_log("HUNTER_test0.nhj","HUNTER_new.nhj")&&renames==1);assert(s.list(18,names,used,total,"HUNTER_new.nhj",&found)&&found==22&&total==23);
    fail_write=true;assert(!s.delete_log("HUNTER_new.nhj")&&deletes==1);fail_write=false;assert(s.delete_log("HUNTER_new.nhj")&&deletes==2);assert(!s.delete_log("HUNTER_new.nhj")&&deletes==2);
    assert(stamp_add({20240228,235959},1).date==20240229);assert(stamp_add({20240229,235959},1).date==20240301);assert(stamp_add({20261231,235959},1).date==20270101);assert(stamp_add({20991231,235959},1).date==0);
    char t[10],f[9],db[7],stamp[18];hlog_time(t,11607);assert(std::string(t)=="   11.607");hlog_time(t,UINT32_MAX);assert(std::string(t)=="1193h02m ");hlog_freq(f,952002);assert(std::string(f)==" 952.002");hlog_db(db,-407);assert(std::string(db)==" -40.7");hlog_db(db,-4000);assert(std::string(db)=="-400.0");hlog_stamp(stamp,{20261214,171501});assert(std::string(stamp)=="14.12.26 17:15:01");
    std::cout<<"F2 PASS: "<<count<<" records each direction, no SD within cached rows, bounded preview, file page/rename/delete and error guards, date/format; viewport bytes="<<sizeof(HlogViewport<HlogSource>)<<"\n";
    return 0;
}
