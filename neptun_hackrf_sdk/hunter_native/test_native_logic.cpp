// SPDX-License-Identifier: GPL-2.0-or-later
#include "lab_features.hpp"
#include "profile_csv.hpp"
#include <cassert>
#include <string>
#include <iostream>
using namespace hunter_bench;
// Test-only adapter retains the prior assertion vocabulary while exercising
// the actual separated production APIs. No legacy algorithm in target code.
struct TestedFeature { unsigned first,last,peak; uint8_t level,background; Shape shape; };
template<class Sink>
bool test_pipeline(const uint8_t* bins,unsigned size,unsigned ref_first,unsigned ref_end,
                   unsigned first,unsigned end,uint8_t delta,Background& bg,Sink sink){
    FrameAssessment a{};
    const bool assessed=assess_frame(bins,size,ref_first,ref_end,first,end,delta,a);
    bg=a.background;
    if(!assessed)return false;
    const bool ok=detect_regions(bins,size,a,[&](Region r){
        Measurement m{};
        return measure_region(bins,size,a,r,m)&&sink(TestedFeature{r.first,r.last,m.peak,m.level,m.background,classify_shape(a,r,m)});
    });
    if(!ok)bg.state=BackgroundState::Invalid;
    return ok;
}
int main(){
    uint8_t bins[16]={20,20,35,37,20,20,50,50,50,20,20,20,20,20,20,20};
    Background bg{};unsigned count=0;
    auto record=[&](TestedFeature x){
        ++count;assert(x.background==20);
        if(count==1)assert(x.first==2&&x.last==4&&x.peak==3&&x.shape==Shape::Narrow);
        if(count==2)assert(x.first==6&&x.last==9&&x.shape==Shape::Broad);
        return true;
    };
    assert(test_pipeline(bins,16,0,16,0,16,15,bg,record));
    assert(count==2&&bg.code==20&&bg.state==BackgroundState::Nominal);
    for(auto& x:bins)x+=10;
    count=0;
    assert(test_pipeline(bins,16,0,16,0,16,15,bg,[&](TestedFeature x){
        ++count;assert(x.background==30);
        if(count==1)assert(x.first==2&&x.last==4);
        if(count==2)assert(x.first==6&&x.last==9);
        return true;
    })&&count==2);
    count=0;assert(test_pipeline(bins,16,0,16,2,4,15,bg,[&](TestedFeature x){
        ++count;assert(x.shape==Shape::Unknown);return true;
    })&&count==1);
    assert(!test_pipeline(bins,16,0,16,0,16,15,bg,[](TestedFeature){return false;}));
    bins[15]=81;
    assert(!test_pipeline(bins,16,0,15,0,15,15,bg,[](TestedFeature){return true;}));
    assert(bg.state==BackgroundState::Invalid);
    for(auto& x:bins)x=0;
    bins[4]=15;
    count=0;assert(test_pipeline(bins,16,0,16,0,16,15,bg,[&](TestedFeature x){
        ++count;assert(x.level==15&&x.background==0);return true;
    })&&count==1&&bg.state==BackgroundState::FloorLimited);
    for(auto& x:bins)x=75;
    assert(test_pipeline(bins,16,0,16,0,16,15,bg,[](TestedFeature){assert(false);return true;})&&bg.state==BackgroundState::HeadroomLimited);
    assert(test_pipeline(bins,16,0,16,4,4,15,bg,[](TestedFeature){assert(false);return true;})&&bg.state==BackgroundState::NoBins);
    assert(!test_pipeline(bins,16,0,16,0,16,0,bg,[](TestedFeature){return true;}));
    assert(!test_pipeline(bins,16,1,16,0,16,15,bg,[](TestedFeature){return true;}));
    for(auto& x:bins)x=40;
    assert(test_pipeline(bins,16,0,16,0,16,15,bg,[](TestedFeature){assert(false);return true;})&&bg.code==40);
    FrameAssessment assessed{};
    assert(assess_frame(bins,16,0,16,0,16,15,assessed));
    unsigned callbacks=0;
    assert(detect_regions(bins,16,assessed,[&](Region){++callbacks;return true;})&&callbacks==0);
    Measurement measured{};
    assert(!measure_region(bins,16,assessed,{4,4},measured));
    assert(!measure_region(bins,16,assessed,{15,17},measured));
    assert(!measure_region(bins,16,assessed,{1,2},measured));
    assert(classify_shape(assessed,{1,2},measured)==Shape::Unknown);
    assert(!detect_regions(bins,8,assessed,[](Region){return true;}));
    const Profile p{6000000,7100000,16,16,15,ProfileKind::Lab,10000};uint8_t data[profile_bytes];Profile q{};
    uint8_t canonical_profile[profile_bytes]{};
    for(auto& b:data)b=0xff;
    assert(encode(p,canonical_profile,sizeof canonical_profile));
    assert(encode(p,data,sizeof data)&&decode(data,sizeof data,q));
    for(unsigned i=0;i<profile_bytes;++i)assert(data[i]==canonical_profile[i]);
    assert(q.start_khz==p.start_khz&&q.stop_khz==p.stop_khz&&q.delta_db==p.delta_db&&q.kind==ProfileKind::Lab&&q.step_khz==10000);
    for(unsigned i=0;i<sizeof data;++i){data[i]^=1;assert(!decode(data,sizeof data,q));data[i]^=1;}
    for(uint8_t version:{uint8_t(1),uint8_t(2)}){
        data[3]=version;put32(data+20,hash(data,20));
        assert(!decode(data,sizeof data,q));
    }
    assert(encode(p,data,sizeof data));
    assert(!encode({1,2,7,16,30},data,sizeof data));
    assert(!encode({1,2,16,16,30,ProfileKind(5),1000},data,sizeof data));
    assert(!encode({1,2,16,16,15,ProfileKind::Lab,123},data,sizeof data));
    char display[30];const Event example{7100000000ULL,1,42,3,Shape::Broad,1,p,20};
    assert(row(example,display,sizeof display)&&std::string(display)=="7100.000 BROAD    -38 +22");
    assert(!row(example,display,4));
    assert(bounded_position(99,0,1)==0&&bounded_position(99,1,1)==0);
    assert(bounded_position(31,32,1)==31&&bounded_position(0,32,-1)==0);
    assert(bounded_position(15,32,-1)==14&&bounded_position(15,32,1)==16);
    assert(!decode(data,sizeof data-1,q));
    auto bad=p;bad.delta_db=0;assert(!encode(bad,data,sizeof data));
    bad.delta_db=81;assert(!encode(bad,data,sizeof data));
    std::string csv;assert(csv_row({7100000000ULL,4294967295u,42,3,Shape::Broad,7,p,20},
        [&](const char* s,size_t n){csv.assign(s,n);return true;}));
    assert(csv=="7100000000,4294967295,-38,-60,22,3,BROAD,UNKNOWN,NOMINAL,7,6000000,7100000,16,16,15,LAB,10000,UNKNOWN,UNKNOWN\n");
    assert(!csv_row({1,0,81,1,Shape::Unknown,1,p,20},[](const char*,size_t){return true;}));
    char d[20];Line l(d,sizeof d);assert(l.decimal(UINT64_MAX));
    assert(std::string(d,l.size())=="18446744073709551615"&&!l.add('x'));
    for(uint64_t value:{0ULL,1ULL,9ULL,10ULL,99ULL,100ULL,999ULL,1000ULL,
        9999ULL,10000ULL,99999ULL,100000ULL,999999ULL,1000000ULL,
        9999999ULL,10000000ULL,99999999ULL,100000000ULL,
        999999999ULL,1000000000ULL,4294967295ULL,4294967296ULL,
        7100000000ULL,18446744073709551615ULL}){
        char out[20];Line line(out,sizeof out);
        assert(line.decimal(value)&&std::string(out,line.size())==std::to_string(value));
    }
    char tiny[1];Line short_line(tiny,sizeof tiny);assert(!short_line.decimal(10));
    char cell[5];assert(padded_cell("AB",2,cell,5)&&std::string(cell,5)=="AB   ");
    assert(padded_cell("",0,cell,5)&&std::string(cell,5)=="     ");
    assert(!padded_cell("123456",6,cell,5));
    for(unsigned a=0;a<=86;++a)for(unsigned b=0;b<=86;++b){
        const auto d=bar_delta(a,b);
        bool pixels[86]{};for(unsigned y=0;y<a;++y)pixels[y]=true;
        assert(!d.erase_count||d.erase_from+d.erase_count<=86);
        assert(!d.draw_count||d.draw_from+d.draw_count<=86);
        for(unsigned y=d.erase_from;y<d.erase_from+d.erase_count;++y)pixels[y]=false;
        for(unsigned y=d.draw_from;y<d.draw_from+d.draw_count;++y)pixels[y]=true;
        for(unsigned y=0;y<86;++y)assert(pixels[y]==(y<b));
    }
    unsigned col=0;
    assert(marker_index(6000000000ULL,6000000,7100000,col)&&col==0);
    assert(marker_index(7100000000ULL,6000000,7100000,col)&&col==119);
    assert(!marker_index(7100000001ULL,6000000,7100000,col));
    assert(!marker_index(5999999999ULL,6000000,7100000,col));
    assert(!marker_index(1,0,0,col));
    Event a{6000000000ULL,1,40,1,Shape::Narrow,1,p,20};
    Event repeat=a;repeat.tick=2;repeat.level=60;
    assert(same_observation(a,repeat));repeat.session=2;assert(!same_observation(a,repeat));
    Event records[3]={a,repeat,example};records[2].session=1;
    uint8_t marks[marker_columns]{};
    event_markers(records,3,1,6000000,7100000,marks);
    assert(marks[0]==31&&marks[119]==32);
    records[1].session=1;
    event_markers(records,3,1,6000000,7100000,marks);
    assert(marks[0]==46);
    event_markers(records,3,3,6000000,7100000,marks);
    for(auto mark:marks)assert(mark==0);
    assert(panel_row(0,0,setup_rows,setup_row_height)==0);
    assert(panel_row(231,183,setup_rows,setup_row_height)==7);
    assert(panel_row(232,183,setup_rows,setup_row_height)==8);
    assert(panel_row(0,184,setup_rows,setup_row_height)==8);
    assert(panel_row(0,-1,setup_rows,setup_row_height)==8);
    assert(panel_row(0,153,log_rows,log_row_height)==6);
    assert(panel_row(0,154,log_rows,log_row_height)==7);
    assert(bounded_position(0,8,-1)==0&&bounded_position(7,8,1)==7);
    assert(bounded_position(2,8,3)==5&&bounded_position(4,8,-3)==1);
    assert(bounded_position(4,8,INT32_MIN)==0&&bounded_position(1,8,INT32_MAX)==7);
    assert(digit_step(7,0)==1000000&&digit_step(7,3)==1000&&digit_step(7,6)==1);
    assert(digit_step(4,0)==1000&&digit_step(4,3)==1&&digit_step(7,7)==0);
    char freq[9];assert(frequency_text(7100000,freq)&&std::string(freq)=="7100.000");
    assert(frequency_text(89000,freq)&&std::string(freq)=="0089.000");
    assert(frequency_text(1,freq)&&std::string(freq)=="0000.001");
    assert(!frequency_text(7100001,freq));
    char16_t numbered[]=u"L___0000.csv";
    assert(slot_digits(numbered+4,0)&&std::u16string(numbered)==u"L___0000.csv");
    assert(slot_digits(numbered+4,42)&&std::u16string(numbered)==u"L___0042.csv");
    assert(slot_digits(numbered+4,9999)&&std::u16string(numbered)==u"L___9999.csv");
    assert(!slot_digits(numbered+4,10000)&&std::u16string(numbered)==u"L___9999.csv");
    assert(!slot_digits(nullptr,0));
    uint8_t active[active_bytes];ActiveSettings original{p,9999,7},restored{};
    uint8_t canonical_active[active_bytes]{};
    for(auto& b:active)b=0xff;
    assert(encode_active(original,canonical_active,sizeof canonical_active));
    assert(encode_active(original,active,sizeof active));
    for(unsigned i=0;i<active_bytes;++i)assert(active[i]==canonical_active[i]);
    assert(encode_active(original,active,sizeof active)&&decode_active(active,sizeof active,restored));
    assert(restored.revision==7&&restored.slot==9999&&equal_profile(restored.profile,p));
    for(unsigned i=0;i<sizeof active;++i){active[i]^=1;assert(!decode_active(active,sizeof active,restored));active[i]^=1;}
    auto invalid=original;invalid.slot=10000;assert(!encode_active(invalid,active,sizeof active));
    invalid=original;invalid.revision=0;assert(!encode_active(invalid,active,sizeof active));
    assert(!decode_active(active,sizeof active-1,restored));
    auto newer=original;newer.revision=8;
    using SS=SlotState;
    // Transport failures must not be treated as missing or valid data.
    assert(record_read_state(true,true,true,24,24)==SS::Valid);
    assert(record_read_state(false,true,true,0,24)==SS::Invalid);
    assert(record_read_state(true,true,true,23,24)==SS::IoError);
    assert(record_read_state(true,false,true,0,24)==SS::IoError);
    assert(record_read_state(true,true,false,24,24)==SS::IoError);
    assert(record_read_state(false,true,false,0,24)==SS::IoError);
    using LR=LegacyRestore;
    for(unsigned ai=0;ai<4;++ai)for(unsigned bi=0;bi<4;++bi){
        const auto sa=SS(ai),sb=SS(bi);
        const LR expected=sa==SS::Missing&&sb==SS::Missing?LR::Initial:
            sa==SS::Invalid&&sb==SS::Missing?LR::InterruptedA:
            sa==SS::Missing&&sb==SS::Invalid?LR::InterruptedB:LR::None;
        assert(legacy_restore(sa,sb)==expected);
    }
    auto choice=choose_active(SS::Valid,SS::Valid,original,newer);assert(choice.found&&choice.writable&&choice.bank==1);
    choice=choose_active(SS::Valid,SS::Invalid,original,newer);assert(choice.found&&choice.writable&&choice.bank==0);
    choice=choose_active(SS::IoError,SS::Valid,original,newer);assert(choice.found&&!choice.writable&&choice.bank==1);
    choice=choose_active(SS::Missing,SS::Missing,original,newer);assert(!choice.found&&choice.writable);
    choice=choose_active(SS::Invalid,SS::Missing,original,newer);assert(!choice.found&&!choice.writable);
    newer=original;newer.slot=2;choice=choose_active(SS::Valid,SS::Valid,original,newer);assert(!choice.found&&!choice.writable);
    IgnoreList ignored{};
    assert(add_ignore(ignored,9999,6000000)&&!add_ignore(ignored,9999,6000000));
    assert(add_ignore(ignored,1,6000000)&&!add_ignore(ignored,10000,1));
    assert(find_ignore(ignored,9999,6000000)==0&&find_ignore(ignored,2,6000000)==ignore_capacity);
    uint8_t indices[32]{};
    assert(ignore_projection(ignored,1,indices)==1&&indices[0]==1);
    assert(event_projection(records,3,0,ignored,9999,indices)==1&&indices[0]==2);
    assert(event_projection(records,3,0,ignored,2,indices)==3);
    assert(event_projection(records,3,4,ignored,2,indices)==0);
    assert(remove_ignore(ignored,0)&&ignored.count==1&&ignored.entries[0].slot==1);
    assert(!remove_ignore(ignored,1));
    original.ignore=ignored;
    assert(encode_active(original,active,sizeof active)&&decode_active(active,sizeof active,restored));
    assert(equal_ignore(restored.ignore,ignored));
    for(unsigned i=0;i<sizeof active;++i){active[i]^=1;assert(!decode_active(active,sizeof active,restored));active[i]^=1;}
    uint8_t legacy[legacy_active_bytes]{};
    legacy[0]='N';legacy[1]='H';legacy[2]='A';legacy[3]=1;
    put32(legacy+4,7);put32(legacy+8,9999);
    assert(encode(p,legacy+12,profile_bytes));put32(legacy+36,hash(legacy,36));
    assert(decode_active(legacy,sizeof legacy,restored)&&restored.ignore.count==0&&restored.slot==9999);
    assert(!decode_active(legacy,1,restored));
    newer=original;newer.ignore.count=0;
    choice=choose_active(SS::Valid,SS::Valid,original,newer);assert(!choice.found&&!choice.writable);
    for(unsigned i=ignored.count;i<ignore_capacity;++i)assert(add_ignore(ignored,2,i));
    assert(!add_ignore(ignored,3,1));
    uint32_t rate=123;
    assert(!settled(19,0,20)&&settled(20,0,20));
    assert(!settled(1,UINT32_MAX-1,4)&&settled(2,UINT32_MAX-1,4));
    assert(capture_page_current(1,1,0,0,0,11,2));
    assert(capture_page_current(2,2,1,11,2,11,2));
    assert(!capture_page_current(2,1,1,11,2,11,2));
    assert(!capture_page_current(2,2,1,11,2,12,2));
    assert(!capture_page_current(2,2,1,11,2,11,3));
    assert(!capture_page_current(0,0,0,0,0,0,0));
    assert(!capture_page_current(3,3,2,11,2,11,2));
    uint32_t service=0;
    assert(add_service_ticks(service,10,13)&&service==3);
    assert(add_service_ticks(service,UINT32_MAX-1u,2u)&&service==7);
    assert(add_service_ticks(service,20,20)&&service==7);
    assert(valid_service_ticks(service,7,true));
    assert(!valid_service_ticks(service,6,true)&&!valid_service_ticks(service,7,false));
    assert(!valid_service_ticks(0,0,true)&&valid_service_ticks(0,1,true));
    service=UINT32_MAX-2u;
    assert(!add_service_ticks(service,0,3)&&service==UINT32_MAX-2u);
    assert(nominal_rate(0,1000000,1250,true,rate)&&rate==800);
    assert(nominal_rate(0,7100000,1,true,rate)&&rate==7100000);
    assert(nominal_rate(100,101,2000,true,rate)&&rate==0);
    assert(!nominal_rate(0,1000000,0,true,rate)&&rate==0);
    assert(!nominal_rate(0,1000000,1250,false,rate)&&rate==0);
    assert(!nominal_rate(100,99,1,true,rate)&&rate==0);
    assert(!nominal_rate(0,7100001,1,true,rate)&&rate==0);
    assert(uint32_t(3u-uint32_t(UINT32_MAX-6u))==10u);
    assert(list_count(32,10)==22&&list_count(10,32)==0);
    assert(list_top(0,4,22)==0&&list_top(3,4,22)==0);
    assert(list_top(4,4,22)==1&&list_top(21,4,22)==18);
    assert(list_top(4,4,23)==1&&list_top(99,4,3)==0);
    assert(list_top(4,0,22)==0&&list_top(4,4,0)==0);
    Event detail{7100000000ULL,UINT32_MAX,42,3,Shape::Broad,7,p,20};
    char value[16];
    assert(detail_value(detail,0,value,sizeof value)&&std::string(value)=="7100000000");
    assert(detail_value(detail,1,value,sizeof value)&&std::string(value)=="-38");
    assert(detail_value(detail,2,value,sizeof value)&&std::string(value)=="-60");
    assert(detail_value(detail,3,value,sizeof value)&&std::string(value)=="+22");
    assert(detail_value(detail,4,value,sizeof value)&&std::string(value)=="3");
    assert(detail_value(detail,5,value,sizeof value)&&std::string(value)=="BROAD");
    assert(detail_value(detail,6,value,sizeof value)&&std::string(value)=="4294967295");
    assert(detail_value(detail,7,value,sizeof value)&&std::string(value)=="7");
    assert(detail_value(detail,8,value,sizeof value)&&std::string(value)=="UNKNOWN");
    assert(detail_value(detail,9,value,sizeof value)&&std::string(value)=="UNKNOWN");
    assert(!detail_value(detail,10,value,sizeof value)&&!detail_value(detail,0,value,2));
    detail.received={2026,12,7,0,9,4};
    assert(detail_value(detail,8,value,sizeof value)&&std::string(value)=="2026-12-07");
    assert(detail_value(detail,9,value,sizeof value)&&std::string(value)=="00:09:04");
    assert(valid_wall({2024,2,29,23,59,59}));
    assert(valid_wall({2000,2,29,0,0,0}));
    assert(!valid_wall({2100,2,29,0,0,0}));
    assert(!valid_wall({2026,4,31,0,0,0}));
    assert(!valid_wall({2026,0,1,0,0,0}));
    assert(!valid_wall({2026,12,7,24,0,0}));
    assert(!valid_wall({2026,12,7,0,60,0}));
    assert(!valid_wall({2026,12,7,0,0,60}));
    std::string stamped;assert(csv_row(detail,[&](const char* d,size_t n){stamped.append(d,n);return true;}));
    assert(stamped=="7100000000,4294967295,-38,-60,22,3,BROAD,UNKNOWN,NOMINAL,7,6000000,7100000,16,16,15,LAB,10000,2026-12-07,00:09:04\n");
    assert(journal_state(0,false)==JournalState::Available);
    assert(journal_state(31,false)==JournalState::Available);
    assert(journal_state(32,false)==JournalState::Full);
    assert(journal_state(32,true)==JournalState::Loss);
    assert(journal_state(0,true)==JournalState::Loss);
    assert(!archive_reusable(0,0,true)&&!archive_reusable(32,31,true));
    assert(archive_reusable(32,32,true)&&!archive_reusable(32,32,false));
    // Archive browsing never mutates the active history.
    Event loaded{};assert(decode_csv_row(stamped.data(),unsigned(stamped.size()),loaded));
    assert(loaded.hz==detail.hz&&loaded.tick==detail.tick&&equal_profile(loaded.profile,detail.profile));
    assert(!decode_csv_row(stamped.data(),unsigned(stamped.size()-1),loaded));
    std::string malformed_row=stamped;malformed_row[0]='x';assert(!decode_csv_row(malformed_row.data(),unsigned(malformed_row.size()),loaded));
    const std::string archive=std::string(archive_header())+stamped+stamped;
    ArchiveScan scan(1);unsigned rows=0;
    for(char ch:archive)assert(scan.feed(&ch,1));
    assert(scan.finish(loaded,rows)&&rows==2&&loaded.hz==detail.hz);
    ArchiveScan truncated(0);assert(truncated.feed(archive.data(),unsigned(archive.size()-1)));
    assert(!truncated.finish(loaded,rows));
    ArchiveScan invalid_header(0);assert(!invalid_header.feed("bad",3));
    assert(!invalid_header.feed(archive.data(),unsigned(archive.size()))&&!invalid_header.finish(loaded,rows));
    ArchiveLoss loss=ArchiveLoss::Loss;
    assert(scan.finish(loaded,rows,&loss)&&loss==ArchiveLoss::Unknown);
    std::string loss_row,no_loss_row;
    assert(csv_row(detail,[&](const char* d,size_t n){loss_row.append(d,n);return true;},ArchiveLoss::Loss));
    assert(csv_row(detail,[&](const char* d,size_t n){no_loss_row.append(d,n);return true;},ArchiveLoss::NoLoss));
    assert(loss_row==stamped.substr(0,stamped.size()-1)+",1\n");
    assert(!decode_csv_row(loss_row.data(),unsigned(loss_row.size()),loaded));
    assert(decode_csv_row(loss_row.data(),unsigned(loss_row.size()),loaded,&loss)&&loss==ArchiveLoss::Loss);
    assert(!decode_csv_row(stamped.data(),unsigned(stamped.size()),loaded,&loss));
    const std::string extended_header=std::string(archive_header()).substr(0,std::string(archive_header()).size()-1)+archive_loss_suffix();
    const std::string extended=extended_header+loss_row+loss_row;
    ArchiveScan loss_scan(1);for(char ch:extended)assert(loss_scan.feed(&ch,1));
    assert(loss_scan.finish(loaded,rows,&loss)&&rows==2&&loss==ArchiveLoss::Loss);
    const std::string complete=extended_header+no_loss_row;
    ArchiveScan complete_scan(0);assert(complete_scan.feed(complete.data(),unsigned(complete.size()))&&complete_scan.finish(loaded,rows,&loss)&&loss==ArchiveLoss::NoLoss);
    const std::string mixed=extended_header+loss_row+no_loss_row;
    ArchiveScan mixed_scan(0);assert(!mixed_scan.feed(mixed.data(),unsigned(mixed.size()))&&!mixed_scan.finish(loaded,rows,&loss));
    ArchiveScan outside(2);assert(outside.feed(archive.data(),unsigned(archive.size()))&&!outside.finish(loaded,rows));
    assert(can_clear_archive(0,0,false)&&can_clear_archive(32,32,true));
    assert(!can_clear_archive(32,31,true)&&!can_clear_archive(1,0,true));
    assert(!can_clear_archive(32,32,false)&&!can_clear_archive(1,1,false));
    std::cout<<"HUNTER_NATIVE_LOGIC_HOST_PASS\n";
}
