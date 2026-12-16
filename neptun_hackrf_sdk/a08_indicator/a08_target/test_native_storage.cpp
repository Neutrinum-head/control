// SPDX-License-Identifier: GPL-2.0-or-later
// Test the production Store with deterministic FatFs I/O failures.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>
#include <fstream>
#include <iterator>
using TCHAR=char16_t;
using UINT=unsigned;
enum FRESULT {FR_OK,FR_NO_FILE,FR_DISK_ERR,FR_EXIST,FR_NO_PATH};
constexpr unsigned FA_READ=1,FA_WRITE=2,FA_CREATE_ALWAYS=8;
struct FIL {unsigned slot{};size_t pos{};bool writing{},open{};};
static std::vector<uint8_t> files[55];
static bool exists[55]{},dirs[4]{},sync_fail{},close_fail{},mkdir_fail{};
static FRESULT f_mkdir(const TCHAR* path){
    if(mkdir_fail)return FR_DISK_ERR;
    const std::u16string_view n(path);
    unsigned i=n==u"/NEPTUN"?0:n==u"/NEPTUN/INDICATOR"?1:n==u"/NEPTUN/INDICATOR/PROFILES"?2:n==u"/NEPTUN/RF_CAL"?3:4;
    if(i>=4||(i&&!dirs[i==2?1:0]))return FR_NO_PATH;
    if(dirs[i])return FR_EXIST;
    dirs[i]=true;return FR_OK;
}
static size_t budget=std::numeric_limits<size_t>::max();
static unsigned matrix_reads[2]{};
static FRESULT f_open(FIL* f,const TCHAR* path,unsigned mode){
    const std::u16string_view name(path);
    unsigned s=0;
    if(name==u"/NEPTUN/RF_CAL/IMPORT.BIN"){if(!dirs[3])return FR_NO_PATH;s=53;}
    else if(name==u"/NEPTUN/RF_CAL/IMPORT.OK"){if(!dirs[3])return FR_NO_PATH;s=54;}
    else if(name==u"/NEPTUN/RF_CAL/NOISE_NEW.BIN"){if(!dirs[3])return FR_NO_PATH;s=52;}
    else if(name==u"/NEPTUN/RF_CAL/MATRIX_A.BIN"){if(!dirs[3])return FR_NO_PATH;s=48;}
    else if(name==u"/NEPTUN/RF_CAL/MATRIX_B.BIN"){if(!dirs[3])return FR_NO_PATH;s=49;}
    else if(name==u"/NEPTUN/RF_CAL/MATRIX_A.OK"){if(!dirs[3])return FR_NO_PATH;s=50;}
    else if(name==u"/NEPTUN/RF_CAL/MATRIX_B.OK"){if(!dirs[3])return FR_NO_PATH;s=51;}
    else if(name==u"/NEPTUN/RF_CAL/CAL_MATRIX.BIN"){if(!dirs[3])return FR_NO_PATH;s=47;}
    else if(name==u"/NEPTUN/RF_CAL/PLAN.BIN"){if(!dirs[3])return FR_NO_PATH;s=46;}
    else if(name==u"/NEPTUN/RF_CAL/CAL_A.BIN"){if(!dirs[3])return FR_NO_PATH;s=44;}
    else if(name==u"/NEPTUN/RF_CAL/CAL_B.BIN"){if(!dirs[3])return FR_NO_PATH;s=45;}
    else if(name==u"/NEPTUN/INDICATOR/GENERAL_A.BIN"){if(!dirs[1])return FR_NO_PATH;s=20;}
    else if(name==u"/NEPTUN/INDICATOR/GENERAL_B.BIN"){if(!dirs[1])return FR_NO_PATH;s=21;}
    else if(name.size()==36&&name.substr(0,28)==u"/NEPTUN/INDICATOR/PROFILES/P"){
        if(!dirs[2])return FR_NO_PATH;
        unsigned n=10*(name[28]-u'0')+name[29]-u'0';
        if(n<1||n>10||name[30]!=u'_'||name[31]<u'A'||name[31]>u'B'||name.substr(32)!=u".NIP")return FR_NO_FILE;
        s=2*(n-1)+unsigned(name[31]-u'A');
    }
    else if(name==u"/NEPTUN_INDICATOR_CFG_A.BIN")s=42;
    else if(name==u"/NEPTUN_INDICATOR_CFG_B.BIN")s=43;
    else if(name==u"/NEPTUN_INDICATOR_B.NIP")s=23;
    else if(name==u"/NEPTUN_INDICATOR_A.NIP")s=22;
    else {
        if(name.size()!=24||name.substr(0,18)!=u"/NEPTUN_INDICATOR_"||
           ((name[18]<u'2'||name[18]>u'9')&&name[18]!=u'A')||name[19]<u'A'||name[19]>u'B'||name.substr(20)!=u".NIP")return FR_NO_FILE;
        s=22+2*(name[18]==u'A'?9u:unsigned(name[18]-u'1'))+(name[19]-u'A');
    }
    if(f->open)return FR_DISK_ERR;
    if(mode&FA_CREATE_ALWAYS){exists[s]=true;files[s].clear();}
    if(!exists[s])return FR_NO_FILE;
    if((s==48||s==49)&&!(mode&FA_WRITE))++matrix_reads[s-48];
    *f={s,0,bool(mode&FA_WRITE),true};return FR_OK;
}
static FRESULT f_read(FIL* f,void* data,UINT n,UINT* done){
    if(!f->open||f->writing||f->pos>files[f->slot].size())return FR_DISK_ERR;
    const auto count=std::min<size_t>(n,files[f->slot].size()-f->pos);
    if(count)std::memcpy(data,files[f->slot].data()+f->pos,count);
    f->pos+=count;*done=UINT(count);return FR_OK;
}
static FRESULT f_write(FIL* f,const void* data,UINT n,UINT* done){
    if(!f->open||!f->writing)return FR_DISK_ERR;
    const size_t count=std::min<size_t>(n,budget);
    auto& v=files[f->slot];const auto* p=static_cast<const uint8_t*>(data);
    if(f->pos+count>v.size())v.resize(f->pos+count);
    if(count)std::memcpy(v.data()+f->pos,p,count);
    f->pos+=count;budget-=count;*done=UINT(count);return FR_OK;
}
static FRESULT f_lseek(FIL* f,size_t pos){
    if(!f->open||pos>files[f->slot].size())return FR_DISK_ERR;
    f->pos=pos;return FR_OK;
}
static FRESULT f_sync(FIL* f){return f->open&&!sync_fail?FR_OK:FR_DISK_ERR;}
static FRESULT f_close(FIL* f){if(close_fail||!f->open)return FR_DISK_ERR;f->open=false;return FR_OK;}
static size_t f_size(FIL* f){return files[f->slot].size();}
#include "native_storage.hpp"
namespace pe=neptun_indicator::profiles;
namespace ns=neptun_indicator::native_storage;
static pe::Profile profile(pe::Entry* entries,uint64_t rev){
    pe::Profile p{};p.entries=entries;p.capacity=1;p.generation=1;p.revision=rev;
    assert(p.name.assign("Lab"));return p;
}
static void reset(){for(unsigned i=0;i<55;++i){files[i].clear();exists[i]=false;}for(auto& d:dirs)d=false;sync_fail=close_fail=mkdir_fail=false;budget=std::numeric_limits<size_t>::max();}
int main(int argc,char** argv){
    // Optional cross-language synthetic fixture, never an SD deployment file.
    if(argc==2){
        std::ifstream input(argv[1],std::ios::binary);
        assert(input);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(input)),{});
        assert(data.size()==24+3*48);
        reset();ns::Store store(true);files[46]=data;exists[46]=true;
        ns::rfcal::Plan plan{};
        assert(store.load_response_plan(plan)&&plan.count==3);
        assert(plan.points[0].context.center==100000000&&plan.points[0].context.rate==20000000);
        assert(plan.points[1].context.center==200000000&&plan.points[1].context.rate==10000000);
        assert(plan.points[2].context.center==299375000&&plan.points[2].context.rate==5000000);
        assert(plan.points[2].context.dc==2&&plan.points[2].context.response_id==3);
        for(size_t off=0;off<data.size();++off)for(unsigned bit=0;bit<8;++bit){
            files[46]=data;files[46][off]^=uint8_t(1u<<bit);
            assert(!store.load_response_plan(plan)&&plan.count==3);
        }
        std::puts("NEPTUN_RF_PLAN_PYTHON_NATIVE_HOST_PASS cases=1344");
        return 0;
    }
    assert(argc==1);
    {
        namespace pc=neptun_indicator::practical_cal;
        reset();ns::Store store(true);
        pc::NoiseSamples samples;
        for(int i=31;i>=0;--i)assert(samples.add(int16_t(-600+i%3)));
        assert(samples.result()==-599&&!samples.add(-600));
        samples.reset();assert(!samples.add(-149)&&samples.count==0);
        for(unsigned i=0;i<32;++i)assert(samples.add(i? -600:-650));
        assert(samples.result()==pc::unavailable);
        assert(pc::noise_count==11904&&pc::noise_key(0).frequency==1&&
            pc::noise_key(11903).frequency==70000&&pc::noise_key(11903).gain==191);
        assert(store.noise_begin()&&store.noise_append(-589));
        store.noise_cancel();assert(files[52].size()==32&&files[52][0]==0);
        assert(store.noise_begin());
        for(unsigned i=0;i<pc::noise_count;++i)assert(store.noise_append(i==0?pc::unavailable:-589));
        assert(!store.noise_append(-589)&&store.noise_finish());
        assert(files[52].size()==95256&&files[52][3]=='2');
        assert(!exists[47]&&!exists[48]&&!exists[49]);
        assert(store.noise_begin());budget=3;
        assert(!store.noise_append(-589));store.noise_cancel();
        budget=std::numeric_limits<size_t>::max();
        assert(files[52][0]==0&&!exists[47]&&!exists[48]);
        std::puts("RFCAL_AUTONOMOUS_NOISE_STORE_HOST_PASS 11904 contexts, cancellation and short write");
    }
    {
        namespace pc=neptun_indicator::practical_cal;
        namespace wire=neptun_indicator::private_codec;
        reset();ns::Store store(true);
        const pc::Key key{1000,72,0};
        pc::Match out{};
        auto check_empty=[&](){
            assert(!out.found&&!out.interpolated&&out.value.correction==pc::unavailable
                   &&out.value.terminated_floor==pc::unavailable);
        };
        auto seed=[&](){out.value.correction=-128;out.value.terminated_floor=-589;out.found=true;out.interpolated=true;};
        seed();assert(!store.practical_lookup(key,out));check_empty();
        std::vector<uint8_t> data(32);
        auto* b=data.data();
        wire::put32(b,pc::magic);wire::put32(b+4,1);
        wire::put32(b+12,pc::rate);wire::put32(b+16,pc::sdk_tag);
        b[24]=0xe8;b[25]=3;b[26]=72;b[27]=0;
        b[28]=0x80;b[29]=0xff;b[30]=0xb3;b[31]=0xfd;
        wire::put32(b+8,pc::digest(2166136261u,b+24,8));
        wire::put32(b+20,wire::checksum(b,20));
        files[47]=data;exists[47]=true;
        assert(store.practical_lookup(key,out)&&out.found&&!out.interpolated
               &&out.value.correction==-128&&out.value.terminated_floor==-589);
        for(size_t i=0;i<data.size();++i){
            files[47]=data;files[47][i]^=1;
            seed();assert(!store.practical_lookup(key,out));check_empty();
        }
        files[47]=data;files[47].pop_back();
        seed();assert(!store.practical_lookup(key,out));check_empty();
        files[47]=data;
        close_fail=true;seed();assert(!store.practical_lookup(key,out));check_empty();
        close_fail=false;
        ns::Store reopened(true);
        assert(reopened.practical_lookup(key,out)&&out.found&&files[47]==data);
        // Actual production Store methods, with the existing deterministic
        // FatFs mock. Tokens here are explicitly synthetic, not hardware IDs.
        struct Source{const std::vector<uint8_t>* bytes;size_t pos;bool closed,fail;};
        auto input=[](void* o,uint8_t* dst,size_t n){
            auto& q=*static_cast<Source*>(o);
            if(q.closed||n>q.bytes->size()-q.pos)return false;
            std::memcpy(dst,q.bytes->data()+q.pos,n);q.pos+=n;return true;
        };
        auto finish=[](void* o){auto& q=*static_cast<Source*>(o);q.closed=true;
            return !q.fail&&q.pos==q.bytes->size();};
        const pc::Context ctx{100000000ull,20000000,1000000,12000000,16,16,0,2,
            pc::Context::Metric::SelectedBandIntegrated};
        pc::VerifiedClient<1> client;pc::Binding binding{};
        const pc::Active first{{42,1,wire::get32(data.data()+8)},uint32_t(data.size())};
        Source src{&data,0,false,false};
        assert(reopened.activate_practical(first,&src,input,finish)&&src.closed);
        assert(reopened.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
        assert(client.get(binding,ctx,out)&&out.found&&out.value.correction==-128);
        const auto old_payload=files[48],old_marker=files[50];
        auto newer=data;newer[28]=0x81;
        wire::put32(newer.data()+8,pc::digest(2166136261u,newer.data()+24,8));
        wire::put32(newer.data()+20,wire::checksum(newer.data(),20));
        const pc::Active next{{42,2,wire::get32(newer.data()+8)},uint32_t(newer.size())};
        // Fail every byte of the new payload and commit marker. Previous
        // generation must survive, including after Store reconstruction.
        for(size_t cut=0;cut<newer.size()+pc::active_bytes;++cut){
            files[49].clear();files[51].clear();exists[49]=exists[51]=false;
            ns::Store writer(true);budget=cut;src={&newer,0,false,false};
            assert(!writer.activate_practical(next,&src,input,finish)&&src.closed);
            budget=std::numeric_limits<size_t>::max();
            ns::Store reader(true);
            assert(reader.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
            assert(client.get(binding,ctx,out)&&out.value.correction==-128);
            assert(files[48]==old_payload&&files[50]==old_marker);
        }
        files[49].clear();files[51].clear();exists[49]=exists[51]=false;
        src={&newer,0,false,true};
        assert(!reopened.activate_practical(next,&src,input,finish));
        assert(reopened.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
        src={&newer,0,false,false};sync_fail=true;
        assert(!reopened.activate_practical(next,&src,input,finish));sync_fail=false;
        assert(reopened.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
        src={&newer,0,false,false};
        assert(reopened.activate_practical(next,&src,input,finish));
        ns::Store rebooted(true);
        matrix_reads[0]=matrix_reads[1]=0;
        assert(rebooted.prepare_active(client,42,&ctx,1,binding)&&binding.revision==2);
        assert(matrix_reads[0]==1&&matrix_reads[1]==1);
        assert(client.get(binding,ctx,out)&&out.value.correction==-127);
        // Invalid context must not retain the previously published binding.
        auto incompatible=ctx;incompatible.sample_rate=10000000;
        assert(!rebooted.prepare_active(client,42,&incompatible,1,binding)&&!binding.revision);
        assert(!client.get(next.binding,ctx,out));
        assert(rebooted.prepare_active(client,42,&ctx,1,binding)&&binding.revision==2);
        assert(!rebooted.prepare_active(client,43,&ctx,1,binding)&&!binding.revision);
        assert(!client.get(next.binding,ctx,out));
        files[51][0]^=1;
        assert(rebooted.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
        files[51][0]^=1;
        files[49][31]^=1;
        matrix_reads[0]=matrix_reads[1]=0;
        assert(rebooted.prepare_active(client,42,&ctx,1,binding)&&binding.revision==1);
        assert(matrix_reads[0]==1&&matrix_reads[1]==1);
        assert(client.get(binding,ctx,out)&&out.value.correction==-128);
        files[49][31]^=1;
        // Same-revision marker, valid distinct payload: explicit conflict.
        auto conflict=next;conflict.binding.revision=1;
        uint8_t marker[pc::active_bytes];pc::encode_active(marker,conflict);
        files[51].assign(marker,marker+sizeof marker);
        assert(!rebooted.prepare_active(client,42,&ctx,1,binding)&&!binding.revision);
        assert(!client.get(first.binding,ctx,out));
        pc::encode_active(marker,next);files[51].assign(marker,marker+sizeof marker);
        close_fail=true;
        assert(!rebooted.prepare_active(client,42,&ctx,1,binding)&&!binding.revision);
        close_fail=false;
        assert(files[47]==data&&files[48]==old_payload&&files[50]==old_marker);
        std::puts("RFCAL_ACTIVE_STORE_HOST_PASS 64 torn-write positions, sync, source close, foreign identity, conflict, cache");
        // Actual device import adapter: synthetic local consent and paired
        // token, not a hardware serial. No automatic installation.
        reset();ns::Store importer(true);
        files[53]=data;exists[53]=true;
        pc::encode_active(marker,first);files[54].assign(marker,marker+sizeof marker);exists[54]=true;
        pc::Active consent{};
        assert(importer.read_import(consent)&&consent.binding.same(first.binding));
        assert(!importer.prepare_import_owner(client,&ctx,1,binding));
        auto wrong=consent;wrong.binding.device_token=43;
        assert(!importer.activate_import(wrong)&&!exists[48]&&!exists[50]);
        assert(importer.activate_import(consent));
        assert(importer.prepare_import_owner(client,&ctx,1,binding)&&binding.revision==1);
        assert(client.get(binding,ctx,out)&&out.value.correction==-128);
        const auto preserved=files[48],preserved_marker=files[50];
        files[53]=newer;
        assert(!importer.activate_import(consent)); // payload swapped, old digest
        assert(files[48]==preserved&&files[50]==preserved_marker);
        auto incoming=next;incoming.binding.revision=1;
        pc::encode_active(marker,incoming);files[54].assign(marker,marker+sizeof marker);
        assert(!importer.activate_import(consent)); // receipt changed since consent
        assert(importer.read_import(consent));
        // Shared publication must preserve the active profile when the new
        // import payload closes with a short write, before marker publication.
        budget=newer.size()-1;
        assert(!importer.activate_import(consent));
        budget=std::numeric_limits<size_t>::max();
        assert(importer.prepare_import_owner(client,&ctx,1,binding)&&binding.revision==1);
        assert(files[48]==preserved&&files[50]==preserved_marker);
        assert(importer.activate_import(consent));
        assert(importer.prepare_import_owner(client,&ctx,1,binding)&&binding.revision==2);
        assert(client.get(binding,ctx,out)&&out.value.correction==-127);
        std::puts("RFCAL_IMPORT_OWNER_HOST_PASS local consent, swapped payload/receipt, A/B and verified client");
        pc::Active current{},previous{};
        assert(importer.read_rollback(current,previous));
        assert(current.binding.revision==2&&previous.binding.revision==1);
        assert(!importer.rollback_import_owner(previous,current)); // stale/reversed consent
        const auto older_marker=files[50],current_marker=files[51];
        const auto older_payload=files[48],current_payload=files[49];
        for(size_t cut=0;cut<pc::active_bytes;++cut){
            files[50]=older_marker;
            ns::Store writer(true);budget=cut;
            assert(!writer.rollback_import_owner(current,previous));
            budget=std::numeric_limits<size_t>::max();
            ns::Store reader(true);
            assert(reader.prepare_import_owner(client,&ctx,1,binding)&&binding.revision==2);
            assert(client.get(binding,ctx,out)&&out.value.correction==-127);
            assert(files[51]==current_marker&&files[48]==older_payload&&files[49]==current_payload);
        }
        files[50]=older_marker;
        ns::Store rollback(true);
        assert(rollback.rollback_import_owner(current,previous));
        assert(!rollback.rollback_import_owner(current,previous)); // old confirmation cannot replay
        ns::Store after_rollback(true);
        matrix_reads[0]=matrix_reads[1]=0;
        assert(after_rollback.prepare_import_owner(client,&ctx,1,binding)&&binding.revision==3);
        assert(matrix_reads[0]==1&&matrix_reads[1]==1);
        assert(client.get(binding,ctx,out)&&out.value.correction==-128);
        assert(files[51]==current_marker&&files[48]==older_payload&&files[49]==current_payload);
        assert(after_rollback.read_rollback(current,previous)&&current.binding.revision==3&&previous.binding.revision==2);
        std::puts("RFCAL_ROLLBACK_HOST_PASS 32 torn marker positions, stale consent, readback, payload preservation");
        std::puts("RFCAL_STORE_FAIL_CLOSED_HOST_PASS");
        reset();
    }
    pe::Entry e[1]{},scratch[1]{},loaded[1]{};
    auto p=profile(e,1);p.count=1;assert(e[0].name.assign("CW"));
    e[0].settings.profile_generation=1;e[0].settings.id=1;
    e[0].settings.range={100000000,110000000};e[0].settings.max_age_us=1000000;e[0].enabled=true;
    assert(pe::valid(p,0,7000000000LL));
    reset();ns::Store initial;assert(initial.save(p,scratch));const auto old=files[0];assert(old.size()==364);
    unsigned cases=0;
    for(size_t cut=0;cut<old.size();++cut){
        reset();exists[0]=true;files[0]=old;
        ns::Store s;auto active=profile(loaded,1);assert(s.load(active,scratch)&&active.revision==1);
        active.revision=2;active.entries[0].lna=24;
        budget=cut;assert(!s.save(active,scratch));assert(files[0]==old);
        ns::Store reboot;active=profile(loaded,1);assert(reboot.load(active,scratch));
        assert(active.revision==1&&active.entries[0].lna==16);++cases;
    }
    reset();exists[0]=true;files[0]=old;
    ns::Store s;auto active=profile(loaded,1);assert(s.load(active,scratch));
    active.revision=2;active.entries[0].lna=24;assert(s.save(active,scratch));assert(files[0]==old);
    ns::Store reboot;active=profile(loaded,1);assert(reboot.load(active,scratch)&&active.revision==2&&active.entries[0].lna==24);
    files[1][120]^=1;ns::Store corrupt;active=profile(loaded,1);assert(corrupt.load(active,scratch)&&active.revision==1);
    reset();exists[0]=true;files[0]=old;ns::Store sync;active=profile(loaded,1);assert(sync.load(active,scratch));active.revision=2;
    sync_fail=true;assert(!sync.save(active,scratch));assert(files[0]==old);
    reset();exists[0]=true;files[0]=old;ns::Store close;active=profile(loaded,1);assert(close.load(active,scratch));active.revision=2;
    close_fail=true;assert(!close.save(active,scratch));assert(files[0]==old);close_fail=false;assert(!close.save(active,scratch));
    reset();ns::Store bank;assert(bank.save(p,scratch));const auto legacy=files[0];
    active=profile(loaded,1);assert(bank.load(active,scratch));
    assert(bank.select(1,active,scratch)&&bank.bank()==1&&active.count==0&&active.name.text()=="PROFILE 2");
    assert(!exists[2]&&!exists[3]); // no implicit writes
    active.count=1;active.entries[0]=e[0];active.entries[0].settings.profile_generation=active.generation;
    active.entries[0].lna=32;++active.revision;assert(bank.save(active,scratch));
    const auto second=files[2];assert(files[0]==legacy);
    assert(bank.select(0,active,scratch)&&active.count==1&&active.entries[0].lna==16);
    assert(bank.select(1,active,scratch)&&active.entries[0].lna==32);
    assert(bank.select(2,active,scratch)&&active.count==0&&active.name.text()=="PROFILE 3");
    assert(bank.select(1,active,scratch)&&active.entries[0].lna==32);
    exists[6]=true;files[6]={1,2,3};
    assert(!bank.select(3,active,scratch)&&bank.bank()==1&&active.entries[0].lna==32);
    budget=100;++active.revision;active.entries[0].lna=40;assert(!bank.save(active,scratch));
    assert(files[2]==second&&files[0]==legacy);budget=std::numeric_limits<size_t>::max();
    assert(bank.select(0,active,scratch)&&bank.select(1,active,scratch)&&active.entries[0].lna==32);
    reset();exists[0]=true;files[0]={1,2,3};ns::Store invalid;
    assert(!invalid.load(active,scratch)&&!invalid.save(p,scratch)&&files[0].size()==3);
    // New banks remain isolated; legacy filenames and records remain unchanged.
    reset();ns::Store ten;assert(ten.save(p,scratch));const auto first=files[0];
    active=profile(loaded,1);assert(ten.load(active,scratch));
    for(unsigned i=1;i<10;++i){
        assert(ten.select(i,active,scratch)&&active.count==0);
        active.count=1;active.entries[0]=e[0];active.entries[0].settings.profile_generation=active.generation;
        active.entries[0].vga=uint8_t(i*2);++active.revision;assert(ten.save(active,scratch));
    }
    assert(active.name.text()=="PROFILE 10"&&files[0]==first);
    for(unsigned i=9;i>0;--i){assert(ten.select(i,active,scratch)&&active.entries[0].vga==i*2);}
    assert(ten.select(0,active,scratch)&&active.entries[0].vga==16);
    ns::General defaults{};assert(!ten.load_general(defaults));
    defaults.lna=32;defaults.vga=26;defaults.external_att_tenths=300;defaults.bank=9;defaults.volume=71;
    assert(ten.save_general(defaults));const auto config_old=files[20];
    assert(config_old.size()==ns::general_bytes);
    const uint8_t expected[24]={'N','I','G',1,1,0,0,0,32,26,0,0,0,0,20,0,44,1,0,9,71,0,0,0};
    assert(std::memcmp(config_old.data(),expected,sizeof expected)==0);
    uint8_t packet[ns::general_bytes];ns::encode_general(packet,defaults,1);
    assert(std::memcmp(config_old.data(),packet,sizeof packet)==0);
    ns::General unchanged{};uint32_t rev=0;
    for(size_t i=0;i<sizeof packet;++i){
        packet[i]^=1;assert(!ns::decode_general(packet,unchanged,rev));packet[i]^=1;
    }
    assert(ns::decode_general(packet,unchanged,rev)&&rev==1&&unchanged.bank==9);
    for(size_t cut=0;cut<28;++cut){
        ns::Store t;ns::General g{};assert(t.load_general(g)&&g.bank==9&&g.lna==32);
        g.bank=2;budget=cut;assert(!t.save_general(g));assert(files[20]==config_old);budget=std::numeric_limits<size_t>::max();
        ns::Store again;ns::General recovered{};assert(again.load_general(recovered)&&recovered.bank==9);
    }
    ns::Store t;ns::General g{};assert(t.load_general(g));g.bank=2;assert(t.save_general(g));
    ns::Store latest;assert(latest.load_general(g)&&g.bank==2&&g.external_att_tenths==300&&g.volume==71);
    files[21][18]^=1;ns::Store damaged;assert(damaged.load_general(g)&&g.bank==9);
    pe::Entry six[8]{};auto fixed=profile(six,5);fixed.capacity=8;fixed.count=1;
    six[0]=e[0];six[0].settings.id=2;six[0].lna=24;
    assert(ns::fill_slots(fixed,defaults)&&fixed.count==6&&six[0].lna==24&&six[1].lna==32);
    assert(six[1].settings.id!=six[0].settings.id&&!six[1].enabled&&pe::valid(fixed,0,7000000000LL));
    fixed.count=7;assert(!ns::fill_slots(fixed,defaults)&&fixed.count==7);
    reset();exists[22]=true;files[22]=old;exists[42]=true;files[42]=config_old;
    ns::Store migrated;active=profile(loaded,1);
    assert(dirs[0]&&dirs[1]&&dirs[2]);
    assert(migrated.load(active,scratch)&&active.revision==1&&files[0]==old&&files[22]==old);
    ns::General migrated_g{};
    assert(migrated.load_general(migrated_g)&&migrated_g.bank==9&&files[42]==config_old&&exists[20]);
    assert(!migrated.recovery_pending());
    for(size_t cut=0;cut<old.size();++cut){
        reset();exists[22]=true;files[22]=old;budget=cut;
        ns::Store interrupted;active=profile(loaded,1);
        assert(interrupted.load(active,scratch)&&interrupted.recovery_pending()&&files[22]==old);
        budget=std::numeric_limits<size_t>::max();
        ns::Store recovered;active=profile(loaded,1);
        assert(recovered.load(active,scratch)&&active.revision==1&&files[22]==old&&files[1]==old);
    }
    reset();exists[22]=true;files[22]=old;exists[0]=exists[1]=true;files[0]={1};files[1]={2};
    ns::Store both_bad;active=profile(loaded,1);
    assert(both_bad.load(active,scratch)&&both_bad.recovery_pending()&&!both_bad.save(active,scratch));
    assert(files[0].size()==1&&files[1].size()==1&&files[22]==old);
    // Every legacy A/B filename must resolve to the same bank, including
    // bank 10 (legacy 'A'), and migration must leave the source untouched.
    for(unsigned bank_index=0;bank_index<10;++bank_index){
        for(unsigned slot=0;slot<2;++slot){
            reset();
            const unsigned source=22+2*bank_index+slot;
            exists[source]=true;files[source]=old;
            ns::Store migrate_bank;active=profile(loaded,1);
            const bool loaded_ok=bank_index?migrate_bank.select(bank_index,active,scratch):migrate_bank.load(active,scratch);
            assert(loaded_ok&&active.count==1&&active.revision==1);
            assert(exists[2*bank_index]&&files[2*bank_index]==old&&files[source]==old);
            ++active.revision;assert(migrate_bank.save(active,scratch));
            assert(exists[2*bank_index+1]&&files[source]==old);
        }
    }
    for(unsigned slot=0;slot<2;++slot){
        reset();exists[42+slot]=true;files[42+slot]=config_old;
        ns::Store migrate_general;ns::General g2{};
        assert(migrate_general.load_general(g2)&&g2.bank==9&&files[42+slot]==config_old);
        g2.bank=1;assert(migrate_general.save_general(g2)&&exists[21]);
        assert(files[42+slot]==config_old);
    }
    std::puts("A09_SHARED_PATH_AB_HOST_PASS profiles=20 general=2");
    reset();mkdir_fail=true;ns::Store no_dir;active=profile(loaded,1);
    assert(no_dir.recovery_pending()&&!no_dir.load(active,scratch)&&!no_dir.save(p,scratch));
    std::puts("A09_DIRECTORY_MIGRATION_HOST_PASS");
    // Real Store implementation with injected FatFs failures; no SD device
    // claim. Independent global calibration records, never profile writes.
    {
    namespace rc=ns::rfcal;
    namespace ro=neptun_indicator::rf_observation;
    ro::Calibration source[3]{
        {{100000000,20000000,1000000,1,600,16,16,0,0},-1100,true,true},
        {{200000000,20000000,1000000,1,600,16,16,0,0},-1110,true,true},
        {{200000000,20000000,1000000,1,600,24,16,0,0},-1030,true,true}};
    ro::Calibration active_cal[3]{},scratch_cal[3]{};
    rc::Table candidate{source,3,3,1},loaded_cal{active_cal,0,3,0},scratch_table{scratch_cal,0,3,0};
    reset();ns::Store cal;
    assert(!cal.save_calibration(candidate,scratch_table)); // load first
    assert(!cal.load_calibration(loaded_cal,scratch_table));
    assert(cal.save_calibration(candidate,scratch_table));
    const auto saved=files[44];assert(saved.size()==rc::header_bytes+3*rc::entry_bytes);
    assert(!exists[45]&&!exists[0]&&!exists[20]);
    assert(!cal.save_calibration(candidate,scratch_table)); // revision replay
    ++candidate.revision;source[0].density_db10=-1120;
    for(size_t cut=0;cut<saved.size();++cut){
        reset();exists[44]=true;files[44]=saved;
        ns::Store writer;assert(writer.load_calibration(loaded_cal,scratch_table)&&loaded_cal.revision==1);
        budget=cut;assert(!writer.save_calibration(candidate,scratch_table));
        assert(files[44]==saved);
        budget=std::numeric_limits<size_t>::max();
        ns::Store reboot;
        assert(reboot.load_calibration(loaded_cal,scratch_table)&&loaded_cal.revision==1&&active_cal[0].density_db10==-1100);
    }
    reset();exists[44]=true;files[44]=saved;
    ns::Store writer;assert(writer.load_calibration(loaded_cal,scratch_table));
    assert(writer.save_calibration(candidate,scratch_table));
    const auto newest=files[45];assert(files[44]==saved);
    ns::Store reboot;assert(reboot.load_calibration(loaded_cal,scratch_table)&&rc::equal(candidate,loaded_cal));
    for(size_t j=0;j<newest.size();++j){
        files[45]=newest;files[45][j]^=1;
        ns::Store damaged;assert(damaged.load_calibration(loaded_cal,scratch_table)&&loaded_cal.revision==1);
    }
    files[45]=newest;files[44]=saved;
    ++candidate.revision;source[0].complete=false;
    ns::Store protected_store;assert(protected_store.load_calibration(loaded_cal,scratch_table));
    assert(!protected_store.save_calibration(candidate,scratch_table)&&files[44]==saved&&files[45]==newest);
    source[0].complete=true;
    auto old_context=source[1];source[1]=source[0];
    assert(!protected_store.save_calibration(candidate,scratch_table));source[1]=old_context;
    sync_fail=true;assert(!protected_store.save_calibration(candidate,scratch_table)&&files[45]==newest);sync_fail=false;
    reset();exists[44]=exists[45]=true;files[44]={1};files[45]={2};
    ns::Store corrupt;assert(!corrupt.load_calibration(loaded_cal,scratch_table));
    assert(!corrupt.save_calibration(candidate,scratch_table)&&files[44][0]==1&&files[45][0]==2);
    reset();exists[44]=true;files[44]=saved;
    ns::Store alias;assert(!alias.load_calibration(loaded_cal,loaded_cal));
    assert(!alias.save_calibration(candidate,scratch_table));
    reset();exists[44]=exists[45]=true;files[44]=saved;files[45]=saved;
    ns::Store ambiguous;
    const auto prior=loaded_cal.revision;
    assert(!ambiguous.load_calibration(loaded_cal,scratch_table)&&loaded_cal.revision==prior);
    assert(!ambiguous.save_calibration(candidate,scratch_table)&&files[44]==saved&&files[45]==saved);
    ro::Calibration small_active[1]{},small_scratch[1]{};
    rc::Table sa{small_active,0,1,0},ss{small_scratch,0,1,0};
    ns::Store too_small;
    assert(!too_small.load_calibration(sa,ss)&&sa.count==0&&too_small.recovery_pending());
    assert(!too_small.save_calibration(candidate,scratch_table));
    std::printf("A09_RF_CAL_AB_HOST_PASS cuts=%zu corruptions=%zu contexts=3\n",saved.size(),newest.size());
    }
    // Complete session -> production A/B Store -> active calibration.
    // Synthetic frames only. No assertion of physical RF qualification.
    {
        namespace rc=ns::rfcal;
        namespace ro=neptun_indicator::rf_observation;
        namespace an=neptun_indicator::adaptive_noise;
        using R=ns::CalibrationRun::Result;
        ro::Context plan[3]={
            {100000000,20000000,1000000,1,600,16,16,0,0},
            {200000000,20000000,1000000,1,600,16,16,0,0},
            {200000000,20000000,1000000,1,600,24,16,0,0}};
        ro::Calibration live[3]{},stage[3]{},verify[3]{};
        rc::Table active{live,0,3,0},staged{stage,0,3,0},readback{verify,0,3,0};
        ns::CalibrationRun run;
        rc::PlanPoint typed[3]{};
        for(unsigned k=0;k<3;++k)
            typed[k]={plan[k],plan[k].center-plan[k].width/2,12000000,12000000};
        auto begin=[&](ns::Store& store,uint64_t epoch){
            // Exercise the exact native typed-plan path in every existing
            // A/B interruption scenario, and retain the legacy Context path
            // in the independent tests below.
            assert(run.begin_from(store,active,staged,readback,typed,3,epoch,true,30,true));
        };
        auto acquire=[&](uint64_t epoch,int16_t density){
            uint64_t sequence=0;
            for(unsigned k=0;k<3;++k){
                assert(run.next()&&ro::same(*run.next(),plan[k]));
                for(unsigned i=0;i<ro::GlobalSession::required;++i){
                    ro::NoiseFrame f{{plan[k],epoch,++sequence,0,true},{an::Status::Ready,int16_t(density-int(k)*10)},-267,false};
                    assert(run.observe(f)==(i+1<ro::GlobalSession::required?R::Accepted:k==2?R::Complete:R::ContextComplete));
                }
                if(k<2)assert(!run.ready()&&!run.commit(true));
            }
            assert(run.ready()&&!run.active());
        };
        reset();ns::Store store;
        assert(!run.begin(store,active,staged,readback,plan,3,7,true,30,true));
        assert(!store.load_calibration(active,readback));
        assert(!run.begin(store,active,staged,readback,plan,3,7,false,30,true));
        assert(!run.begin(store,active,staged,readback,plan,3,7,true,30,false));
        assert(!run.begin(store,active,active,readback,plan,3,7,true,30,true));
        assert(!run.begin(store,active,staged,staged,plan,3,7,true,30,true));
        assert(!run.begin(store,active,staged,readback,plan,4,7,true,30,true));
        assert(!run.begin(store,active,staged,readback,&live[0].context,1,7,true,30,true));
        assert(!run.begin(store,active,staged,readback,&verify[0].context,1,7,true,30,true));
        auto bad=typed[1];typed[1].context=typed[0].context;
        assert(!run.begin_from(store,active,staged,readback,typed,3,7,true,30,true));
        typed[1]=bad;
        assert(run.begin(store,active,staged,readback,plan,3,7,true,30,true));
        run.cancel();
        begin(store,7);
        ++typed[0].context.center;
        assert(ro::same(*run.next(),plan[0]));
        --typed[0].context.center;
        ro::NoiseFrame frame{{plan[0],7,1,0,true},{an::Status::Ready,-1000},-267,false};
        assert(run.observe(frame)==R::Accepted&&!run.commit(true));
        frame.observation.context=plan[1];++frame.observation.sequence;
        assert(run.observe(frame)==R::Rejected&&run.samples()==0);
        run.cancel();assert(!run.commit(true)&&!exists[44]&&!exists[45]&&!active.count);
        begin(store,8);acquire(8,-1000);
        assert(!run.commit(false)&&!exists[44]&&!active.count);
        assert(run.commit(true)&&active.revision==1&&active.count==3&&live[0].density_db10==-1000);
        assert(!run.ready()&&!run.commit(true)&&!exists[45]);
        const auto old=files[44];assert(old.size()==rc::header_bytes+3*rc::entry_bytes);
        unsigned failures=0;
        for(size_t cut=0;cut<old.size();++cut){
            reset();exists[44]=true;files[44]=old;
            ns::Store writer;assert(writer.load_calibration(active,readback));
            begin(writer,9);acquire(9,-1050);
            budget=cut;
            assert(!run.commit(true)&&active.revision==1&&live[0].density_db10==-1000);
            assert(files[44]==old&&!exists[0]&&!exists[20]);
            run.cancel();budget=std::numeric_limits<size_t>::max();
            ns::Store reboot;assert(reboot.load_calibration(active,readback)&&active.revision==1);
            ++failures;
        }
        reset();exists[44]=true;files[44]=old;
        ns::Store writer;assert(writer.load_calibration(active,readback));
        begin(writer,10);acquire(10,-1050);
        sync_fail=true;
        assert(!run.commit(true)&&active.revision==1&&live[0].density_db10==-1000&&files[44]==old);
        sync_fail=false;run.cancel();
        // Start again after restoring the exact prior durable slot.
        reset();exists[44]=true;files[44]=old;
        ns::Store final_store;assert(final_store.load_calibration(active,readback));
        begin(final_store,11);acquire(11,-1050);
        ++active.revision;assert(!run.commit(true)&&!exists[45]);--active.revision;
        assert(run.commit(true)&&active.revision==2&&live[2].density_db10==-1070&&files[44]==old);
        assert(!exists[0]&&!exists[20]);
        ns::Store reboot;assert(reboot.load_calibration(active,readback)&&active.revision==2&&live[2].density_db10==-1070);
        const auto shared_a=files[44],shared_b=files[45];
        // A separate consumer sees exactly the same committed table.
        // It creates no INDICATOR directories and modifies no file.
        reset();files[44]=shared_a;files[45]=shared_b;exists[44]=exists[45]=true;
        ns::SharedCalibrationReader reader;
        ro::Calibration consumer_data[3]{},consumer_scratch[3]{};
        rc::Table consumer{consumer_data,0,3,0},temp{consumer_scratch,0,3,0};
        assert(reader.load(consumer,temp)&&consumer.revision==2&&consumer.count==3);
        ro::Observation obs{plan[2],21,1,0,true};
        assert(ro::find(consumer.entries,consumer.count,obs)==consumer_data+2);
        ++obs.context.response_id;assert(!ro::find(consumer.entries,consumer.count,obs));
        assert(dirs[0]&&dirs[3]&&!dirs[1]&&!dirs[2]&&files[44]==shared_a&&files[45]==shared_b);
        for(unsigned i=0;i<44;++i)assert(!exists[i]);
        std::puts("NEPTUN_SHARED_RF_CAL_READER_HOST_PASS");
        std::printf("A09_GLOBAL_CAL_TRANSACTION_HOST_PASS contexts=3 cuts=%u\n",failures);
    }
    // Admission arithmetic matches the pinned allocator's conservative
    // lower bound; aggregate free alone cannot justify an allocation.
    {
        namespace h=ns::cal_heap;
        static_assert(h::permit(20296,8408,1,8192));
        static_assert(!h::permit(20296,4280,1,8192));
        static_assert(!h::permit(0,28672,7,8192));
        static_assert(h::permit(16384+8+8,0,0,8));
        static_assert(!h::permit(16384+8+7,0,0,8));
        static_assert(!h::permit(SIZE_MAX,1,1,8));
        static_assert(!h::permit(SIZE_MAX,0,0,SIZE_MAX));
        assert(!h::array<uint64_t>(0)&&!h::array<uint64_t>(SIZE_MAX));
        auto a=h::array<uint64_t>(3);
        assert(a&&a[0]==0&&a[2]==0);
        std::puts("A09_CAL_HEAP_ADMISSION_HOST_PASS");
    }
    // Measured plan integrity/geometry, read-only storage and fail-closed
    // publication. Fixture values are synthetic, never physical evidence.
    {
        namespace rc=ns::rfcal;
        namespace ro=neptun_indicator::rf_observation;
        using namespace neptun_indicator;
        reset();ns::Store store;
        rc::Plan plan{};
        assert(!store.load_response_plan(plan)&&!plan.count&&!exists[46]);
        const ro::Calibration c{{100000000,20000000,1000000,1,600,16,16,0,0},0,true,true};
        uint8_t h[rc::header_bytes]{},b[rc::plan_entry_bytes]{},context[rc::entry_bytes];
        // Independent scalar wire oracle for both context transfer spans.
        unsigned codec_cases=0;
        uint32_t seed=0x83bc9017u;
        auto random=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
        for(unsigned j=0;j<8192;++j){
            auto q=c;
            q.context.center=uint64_t(random())<<32|random();
            q.context.rate=random();q.context.width=random();q.context.response_id=random();
            q.context.enbw_db10=int16_t(int(random()&65535u)-32768);
            q.density_db10=int16_t(int(random()&65535u)-32768);
            q.context.lna=uint8_t(random());q.context.vga=uint8_t(random());
            q.context.amp=uint8_t(random());q.context.dc=uint8_t(random());
            uint8_t reference[rc::entry_bytes]{};
            private_codec::put64(reference,q.context.center);
            private_codec::put32(reference+8,q.context.rate);
            private_codec::put32(reference+12,q.context.width);
            private_codec::put32(reference+16,q.context.response_id);
            rc::put16(reference+20,q.context.enbw_db10);
            rc::put16(reference+22,q.density_db10);
            reference[24]=q.context.lna;reference[25]=q.context.vga;
            reference[26]=q.context.amp;reference[27]=q.context.dc;
            rc::encode_entry(context,q);
            assert(!std::memcmp(context,reference,sizeof context));
            auto r=rc::decode_context(context);
            assert(ro::same(r,q.context));
            // Each field difference must be seen, regardless of padding.
            r.center^=1;assert(!ro::same(r,q.context));r.center^=1;
            r.rate^=1;assert(!ro::same(r,q.context));r.rate^=1;
            r.width^=1;assert(!ro::same(r,q.context));r.width^=1;
            r.response_id^=1;assert(!ro::same(r,q.context));r.response_id^=1;
            r.enbw_db10^=1;assert(!ro::same(r,q.context));r.enbw_db10^=1;
            r.lna^=1;assert(!ro::same(r,q.context));r.lna^=1;
            r.vga^=1;assert(!ro::same(r,q.context));r.vga^=1;
            r.amp^=1;assert(!ro::same(r,q.context));r.amp^=1;
            r.dc^=1;assert(!ro::same(r,q.context));r.dc^=1;
            assert(ro::same(r,q.context));++codec_cases;
        }
        std::printf("A09_UNIFIED_RF_CODEC_HOST_PASS cases=%u\n",codec_cases);
        rc::encode_entry(context,c);std::memcpy(b,context,sizeof context);
        private_codec::put64(b+28,99500000);
        private_codec::put32(b+36,12000000);private_codec::put32(b+40,12000000);
        private_codec::put32(b+44,private_codec::checksum(b,44));
        h[0]='N';h[1]='R';h[2]='P';h[3]=1;
        private_codec::put32(h+4,1);
        private_codec::put32(h+8,profile_storage::combine(2166136261u,private_codec::get32(b+44)));
        private_codec::put32(h+20,private_codec::checksum(h,20));
        files[46].assign(h,h+sizeof h);files[46].insert(files[46].end(),b,b+sizeof b);exists[46]=true;
        const auto original=files[46];
        assert(store.load_response_plan(plan)&&plan.count==1&&rc::point_valid(plan.points[0]));
        assert(ro::same(plan.points[0].context,c.context)&&files[46]==original);
        const auto* prior=plan.points.get();
        unsigned checks=0;
        for(size_t off=0;off<original.size();++off)for(unsigned bit=0;bit<8;++bit){
            files[46]=original;files[46][off]^=uint8_t(1u<<bit);
            assert(!store.load_response_plan(plan)&&plan.points.get()==prior&&plan.count==1);
            ++checks;
        }
        files[46]=original;
        auto point=plan.points[0];point.start++;assert(!rc::point_valid(point));
        point=plan.points[0];point.context.response_id=0;assert(!rc::point_valid(point));
        point=plan.points[0];point.usable=20000001;assert(!rc::point_valid(point));
        point=plan.points[0];point.rf_bandwidth=10000000;assert(!rc::point_valid(point));
        point=plan.points[0];point.usable=point.context.width;assert(!rc::point_valid(point));
        close_fail=true;assert(!store.load_response_plan(plan)&&plan.points.get()==prior);
        close_fail=false;assert(files[46]==original&&!exists[44]&&!exists[45]);
        std::printf("A09_MEASURED_RF_PLAN_HOST_PASS bit_faults=%u\n",checks);
        // Use the real read-only session owner and actual production
        // Store/NRP1/NRC1 decoder, not a stubbed reference lookup.
        // All files/measurements here are synthetic HOST fixtures.
        ns::ReceiverCalibration receiver;
        assert(!receiver.load()&&!receiver.ready());
        reset();files[46]=original;exists[46]=true;
        ns::Store writer(true);
        auto calibrated=c;calibrated.density_db10=-1100;
        ro::Calibration active_value{},scratch_value{};
        rc::Table active{&active_value,0,1,0},scratch{&scratch_value,0,1,0};
        assert(!writer.load_calibration(active,scratch));
        assert(writer.save_calibration({&calibrated,1,1,1},scratch));
        const auto prior_cal=files[44];
        assert(receiver.load()&&receiver.ready());
        // Compare disposable single-array selection with the independent
        // published-table API. Both inspect both A/B slots and reread.
        {
            ns::SharedCalibrationReader reader;
            ro::Calibration selected{},oracle{},temp{};
            rc::Table one{&selected,0,1,0},old{&oracle,0,1,0},work{&temp,0,1,0};
            assert(reader.snapshot(one)&&reader.load(old,work)&&rc::equal(one,old));
            rc::PlanHeader header{};
            uint64_t start=0;
            assert(reader.probe(header)&&reader.match(header,one,&start)&&start==99500000);
            ++header.digest;assert(!reader.match(header,one,&start));
            --header.digest;++header.count;assert(!reader.match(header,one,&start));
        }
        const ns::ReceiverCalibration::Actual actual{99500000,100500000,100000000,
                                                    20000000,12000000,16,16,0,0};
        auto project=[&](const ns::ReceiverCalibration::Actual& a){
            return receiver.project(a,9,1,0,true,-400);
        };
        assert(project(actual)==100); // -40 - (-110) - 60 = 10 dB
        auto wrong=actual;
        unsigned rejected=0;
        auto reject=[&](){assert(project(wrong)==adaptive_noise::unavailable);wrong=actual;++rejected;};
        ++wrong.start;reject();++wrong.stop;reject();++wrong.center;reject();
        wrong.rate=10000000;reject();wrong.rf_bandwidth=10000000;reject();
        wrong.lna=24;reject();wrong.vga=18;reject();wrong.amp=1;reject();wrong.dc=1;reject();
        assert(receiver.project(actual,0,1,0,true,-400)==adaptive_noise::unavailable);
        assert(receiver.project(actual,9,0,0,true,-400)==adaptive_noise::unavailable);
        assert(receiver.project(actual,9,1,1,true,-400)==adaptive_noise::unavailable);
        assert(receiver.project(actual,9,1,0,false,-400)==adaptive_noise::unavailable);
        assert(receiver.project(actual,9,1,0,true,-32768)==adaptive_noise::unavailable);
        assert(receiver.project(actual,9,1,0,true,32)==adaptive_noise::unavailable);
        // Session owns a stable snapshot, no SD traffic in projection.
        for(unsigned k=0;k<4096;++k)assert(project(actual)==100);
        // Independent former hot-path oracle: complete old matches()
        // and excess() for every int16 input, including all sentinels.
        const ro::Observation observed{calibrated.context,9,1,0,true};
        unsigned exact_cases=0;
        for(int total=-32768;total<=32767;++total){
            int16_t expected=adaptive_noise::unavailable;
            if(ro::matches(calibrated,observed))
                adaptive_noise::excess({adaptive_noise::Status::Ready,calibrated.density_db10},
                    int16_t(total),observed.context.enbw_db10,expected);
            assert(receiver.project(actual,9,1,0,true,int16_t(total))==expected);
            ++exact_cases;
        }
        std::printf("A09_RECEIVER_CAL_PRECHECKED_HOST_PASS levels=%u\n",exact_cases);
        assert(files[46]==original&&files[44]==prior_cal&&!exists[45]);
        auto mutated=original;
        // Change response identity and repair all checksums: a valid but
        // different measured plan must not match the old NRC1 table.
        private_codec::put32(mutated.data()+24+16,2);
        const auto sum=private_codec::checksum(mutated.data()+24,44);
        private_codec::put32(mutated.data()+24+44,sum);
        private_codec::put32(mutated.data()+8,profile_storage::combine(2166136261u,sum));
        private_codec::put32(mutated.data()+20,private_codec::checksum(mutated.data(),20));
        files[46]=mutated;
        assert(project(actual)==100);
        assert(!receiver.load()&&!receiver.ready()&&project(actual)==adaptive_noise::unavailable);
        files[46]=original;assert(receiver.load()&&project(actual)==100);
        receiver.reset();assert(!receiver.ready()&&project(actual)==adaptive_noise::unavailable);
        // New consumer must refuse ambiguous valid equal revisions, and
        // preserve original recovery when one slot is damaged.
        files[45]=prior_cal;exists[45]=true;
        assert(!receiver.load()&&!receiver.ready());
        files[45][0]^=1;
        assert(receiver.load()&&project(actual)==100);
        receiver.reset();files[45].clear();exists[45]=false;
        for(size_t off=0;off<original.size();++off){
            files[46]=original;files[46][off]^=1;
            assert(!receiver.load()&&!receiver.ready()&&project(actual)==adaptive_noise::unavailable);
        }
        files[46]=original;
        close_fail=true;assert(!receiver.load()&&!receiver.ready());close_fail=false;
        assert(receiver.load()&&project(actual)==100);receiver.reset();
        assert(files[44]==prior_cal&&files[46]==original&&!exists[45]);
        std::printf("A09_RECEIVER_CAL_CONSUMER_HOST_PASS rejected_geometry=%u projections=4096\n",rejected);
    }
    std::puts("A08_F17_TEN_BANKS_GENERAL_RECOVERY_HOST_PASS");
    std::puts("A08_PROFILE_BANKS_HOST_PASS");
    std::printf("A08_NATIVE_STORAGE_RECOVERY_PASS cuts=%u\n",cases);
}
