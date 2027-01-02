// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only cooperative scan; one validated NHJ traversal per file per requested page.
#pragma once
#include "hlog_browser.hpp"
#include "hlog_fat_source.hpp"
#include "hlog_search_core.hpp"
#include "hlog_rank.hpp"
#include <new>
namespace ui::external_app::neptun_ui_lab {
namespace sr=neptun::search;
namespace rk=neptun::ranking;
__attribute__((noinline)) inline void reset_archive_reader(hm::ArchiveReader& reader){reader.~ArchiveReader();::new(static_cast<void*>(&reader)) hm::ArchiveReader{};}
class ArchiveSearch {
public:
    enum class State:uint8_t {idle,running,done,stopped,error};
    ArchiveSearch(){::new(static_cast<void*>(&storage_.pages)) sr::Pages;}
    ~ArchiveSearch(){destroy_storage();}
    ArchiveSearch(const ArchiveSearch&)=delete;ArchiveSearch& operator=(const ArchiveSearch&)=delete;
    bool begin(HlogSource& src,const sr::Query& q,const char* single,uint64_t records_first=0,uint64_t files_first=0,bool ranking=false){
        select_storage(ranking);if(ranking_)storage_.rank.reset();else storage_.pages.reset(records_first,files_first);pass_xor_=pass_sum_=reference_xor_=reference_sum_=reference_valid_=0;
        const bool file_ok=src.close(),dir_ok=src.scan_close();
        if(!file_ok||!dir_ok){state_=State::error;return false;}
        state_=State::idle;query_=q;quality_={};index_=frames_=0;file_open_=false;single_done_=false;name_[0]=0;
        if(!src.picks.begin(src)||!q.valid()||(q.scope==sr::Scope::file&&(!single||!*single||std::strlen(single)>=sizeof name_))){state_=State::error;return false;}
        if(q.scope!=sr::Scope::saved)
            src.picks.query(q.scope==sr::Scope::only?fac::Op::only:q.scope==sr::Scope::except?fac::Op::exclude:fac::Op::all);
        if(q.scope==sr::Scope::file)std::strcpy(name_,single);
        else if(!src.scan_begin()){state_=State::error;return false;}
        state_=State::running;return true;
    }
    void stop(HlogSource& src){if(running())finish(src,State::stopped);}
    void step(HlogSource& src,unsigned budget=128){
        while(running()&&budget--){
            if(!file_open_){
                if(query_.scope==sr::Scope::file){if(single_done_){end_pass(src);break;}single_done_=true;}
                else{const auto d=src.scan_next(name_);if(d==HlogSource::Scan::skip)continue;if(d==HlogSource::Scan::end){end_pass(src);break;}if(d==HlogSource::Scan::error){finish(src,State::error);break;}}
                if(quality_.visited==UINT32_MAX){finish(src,State::error);break;}++quality_.visited;
                if(!sr::name_matches(name_,query_.name)){++quality_.skipped;continue;}
                if(!src.open(name_)){++quality_.bad;if(!src.close())finish(src,State::error);continue;}
                identity_=fac::seed;file_open_=true;frames_=src.frames();index_=file_unknown_=filtered_ordinal_=0;reset_archive_reader(reader_);origin_key_=0;if(!ranking_)storage_.pages.begin_file();if(ranking_){file_hash_=2166136261u;for(const char* c=name_;*c;++c)file_hash_=(file_hash_^uint8_t(*c))*16777619u;}continue;
            }
            hm::ArchiveFrame frame{};hunter_pro::p02::Observation obs{};uint32_t merge=0;bool observation=false;
            if(!src.read_at(index_,frame)||!reader_.consume(frame,obs,merge,observation)){
                reject(src);continue;
            }
            if(src.picks.filter()!=fac::Op::all)identity_=fac::fingerprint(identity_,frame.bytes,48);
            ++quality_.scanned;if(ranking_)file_hash_=(file_hash_^frame.raw(11))*16777619u;
            if(observation){
                const uint32_t rtc=origin_key_?ck::add(origin_key_,obs.session_ms/1000u):0;
                if(hm::in_window(query_,obs,rtc)){
                    if(!obs.reserved)++file_unknown_;
                    if(fac::accepts(query_.ignore,obs.reserved)){
                        ++filtered_ordinal_;
                        if(ranking_)storage_.rank.add(obs.khz,obs.frame,obs.db10);
                        else if(!storage_.pages.add(name_,frame.bytes,index_,filtered_ordinal_,rtc)){finish(src,State::error);break;}
                    }
                }
            }else if((!ranking_||query_.rtc.enabled)&&(frame.raw(0)&255u)==hm::ArchiveFrame::origin)origin_key_=hm::validated_origin_key(frame);
            ++index_;
            if(index_==frames_){
                if(!reader_.complete()){reject(src);continue;}
                // Commit only after EOF, CRC and sequence validation and successful close.
                if(!src.close()){finish(src,State::error);break;}
                file_open_=false;
                const int include=src.picks.accept(src,name_,frames_,identity_);
                if(include<0){finish(src,State::error);break;}
                if(!include){discard_pending();++quality_.skipped;continue;}
                ++quality_.valid;quality_.commit(frame,file_unknown_);
                if(ranking_){if(!storage_.rank.commit()){finish(src,State::error);break;}pass_xor_^=file_hash_;pass_sum_+=file_hash_;}else if(!storage_.pages.commit(name_,!query_.observation_filter())){finish(src,State::error);break;}
            }
        }
    }
    const fac::Quality& quality()const{return quality_;}
    bool running()const{return state_==State::running;}State state()const{return state_;}
    const sr::Pages& pages()const{return storage_.pages;}
    bool ranking()const{return ranking_;}const rk::Ranker& ranks()const{return storage_.rank;}
    uint32_t visited()const{return quality_.visited;}uint32_t valid()const{return quality_.valid;}uint32_t bad()const{return quality_.bad;}uint32_t skipped()const{return quality_.skipped;}
    uint64_t scanned()const{return quality_.scanned;}uint32_t index()const{return index_;}uint32_t frames()const{return frames_;}const char* current_name()const{return name_;}
private:
    void end_pass(HlogSource& src){
        if(ranking_){
            if(storage_.rank.pass()==1){reference_xor_=pass_xor_;reference_sum_=pass_sum_;reference_valid_=quality_.valid;}
            else if(reference_xor_!=pass_xor_||reference_sum_!=pass_sum_||reference_valid_!=quality_.valid){finish(src,State::error);return;}
            if(storage_.rank.finish_pass()){
                if(!src.scan_close()||(query_.scope!=sr::Scope::file&&!src.scan_begin())){finish(src,State::error);return;}
                quality_.visited=quality_.valid=quality_.bad=quality_.skipped=0;quality_.affected=quality_.stopped=0;quality_.unknown=quality_.fifo=quality_.store=quality_.detector=0;single_done_=false;pass_xor_=pass_sum_=0;return;
            }
        }
        finish(src,State::done);
    }
    void reject(HlogSource& src){++quality_.bad;discard_pending();file_open_=false;if(!src.close())finish(src,State::error);}
    void finish(HlogSource& src,State result){discard_pending();file_open_=false;const bool file_ok=src.close();const bool dir_ok=src.scan_close();state_=file_ok&&dir_ok?result:State::error;}
    void destroy_storage(){if(ranking_)storage_.rank.~Ranker();else storage_.pages.~Pages();}
    void select_storage(bool ranking){if(ranking==ranking_)return;destroy_storage();ranking_=ranking;if(ranking_)::new(static_cast<void*>(&storage_.rank)) rk::Ranker;else ::new(static_cast<void*>(&storage_.pages)) sr::Pages;}
    void discard_pending(){if(ranking_)storage_.rank.discard();else storage_.pages.discard();}
    State state_=State::idle;bool file_open_=false,single_done_=false,ranking_=false;
    fac::Quality quality_{};uint32_t index_=0,frames_=0;
    // Assigned before processing the first frame of each file.
    uint32_t identity_,file_unknown_,filtered_ordinal_,origin_key_;
    uint32_t file_hash_,pass_xor_,pass_sum_,reference_xor_,reference_sum_,reference_valid_;
    char name_[HlogSource::name_capacity]{};
    sr::Query query_{};hm::ArchiveReader reader_{};
    union Storage {sr::Pages pages;rk::Ranker rank;Storage(){}~Storage(){}} storage_;
};
}
