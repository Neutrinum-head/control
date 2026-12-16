// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only cooperative scan; one validated NHJ traversal per file per requested page.
#pragma once
#include "hlog_browser.hpp"
#include "hlog_fat_source.hpp"
#include "hlog_search_core.hpp"
namespace ui::external_app::neptun_ui_lab {
namespace sr=neptun::search;
inline uint64_t rtc_key(HlogStamp s){return stamp_valid(s)?uint64_t(s.date)*1000000u+s.time:0;}
class ArchiveSearch {
public:
    enum class State:uint8_t {idle,running,done,stopped,error};
    bool begin(HlogSource& src,const sr::Query& q,const char* single,uint64_t records_first=0,uint64_t files_first=0){
        pages_.reset(records_first,files_first);
        const bool file_ok=src.close(),dir_ok=src.scan_close();
        if(!file_ok||!dir_ok){state_=State::error;return false;}
        state_=State::idle;query_=q;visited_=valid_=bad_=skipped_=0;scanned_=0;index_=frames_=0;file_open_=false;single_done_=false;name_[0]=0;
        if(!q.valid()||(q.scope==sr::Scope::file&&(!single||!*single||std::strlen(single)>=sizeof name_))){state_=State::error;return false;}
        if(q.scope==sr::Scope::file)std::strcpy(name_,single);
        else if(!src.scan_begin()){state_=State::error;return false;}
        state_=State::running;return true;
    }
    void stop(HlogSource& src){if(running())finish(src,State::stopped);}
    void step(HlogSource& src,unsigned budget=128){
        while(running()&&budget--){
            if(!file_open_){
                if(query_.scope==sr::Scope::file){if(single_done_){finish(src,State::done);break;}single_done_=true;}
                else{const auto d=src.scan_next(name_);if(d==HlogSource::Scan::skip)continue;if(d==HlogSource::Scan::end){finish(src,State::done);break;}if(d==HlogSource::Scan::error){finish(src,State::error);break;}}
                if(visited_==UINT32_MAX){finish(src,State::error);break;}++visited_;
                if(!sr::name_matches(name_,query_.name)){++skipped_;continue;}
                if(!src.open(name_)){++bad_;if(!src.close())finish(src,State::error);continue;}
                file_open_=true;frames_=src.frames();index_=0;reader_=hm::ArchiveReader{};pages_.begin_file();continue;
            }
            hm::ArchiveFrame frame{};hunter_pro::p02::Observation obs{};uint32_t merge=0;bool observation=false;
            if(!src.read_at(index_,frame)||!reader_.consume(frame,obs,merge,observation)||(!index_&&frame.word(0)!=3)){
                reject(src);continue;
            }
            ++scanned_;
            if(observation){
                const auto origin=reader_.origin_before();const auto stamp=stamp_add({origin.date,origin.time},obs.session_ms/1000u);
                const sr::Sample sample{obs.khz,obs.session_ms,obs.width_khz,obs.db10,obs.bg10,rtc_key(stamp)};
                if(sr::matches(query_,sample)){
                    sr::Hit hit{};std::strcpy(hit.name,name_);std::memcpy(hit.frame,frame.bytes,sizeof hit.frame);hit.physical=index_;hit.ordinal=reader_.observations();hit.rtc=sample.rtc;
                    if(!pages_.add(hit)){finish(src,State::error);break;}
                }
            }
            ++index_;
            if(index_==frames_){
                if(!reader_.complete()){reject(src);continue;}
                const uint64_t start=rtc_key({reader_.rtc_date(),reader_.rtc_time()});
                // Commit only after EOF, CRC and sequence validation and successful close.
                if(!src.close()){finish(src,State::error);break;}
                file_open_=false;++valid_;
                if(!pages_.commit(name_,start,!query_.observation_filter())){finish(src,State::error);break;}
            }
        }
    }
    bool running()const{return state_==State::running;}State state()const{return state_;}
    const sr::Pages& pages()const{return pages_;}
    uint32_t visited()const{return visited_;}uint32_t valid()const{return valid_;}uint32_t bad()const{return bad_;}uint32_t skipped()const{return skipped_;}
    uint64_t scanned()const{return scanned_;}uint32_t index()const{return index_;}uint32_t frames()const{return frames_;}const char* current_name()const{return name_;}
private:
    void reject(HlogSource& src){++bad_;pages_.discard();file_open_=false;if(!src.close())finish(src,State::error);}
    void finish(HlogSource& src,State result){pages_.discard();file_open_=false;const bool file_ok=src.close();const bool dir_ok=src.scan_close();state_=file_ok&&dir_ok?result:State::error;}
    sr::Query query_{};sr::Pages pages_{};hm::ArchiveReader reader_{};State state_=State::idle;
    char name_[HlogSource::name_capacity]{};uint32_t visited_=0,valid_=0,bad_=0,skipped_=0,index_=0,frames_=0;uint64_t scanned_=0;
    bool file_open_=false,single_done_=false;
};
}
