// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "hlog_fat_source.hpp"
#include "hlog_browser.hpp"
#include "hlog_catalog.hpp"
namespace ui::external_app::neptun_ui_lab {
namespace catalog=::neptun::hlog;
struct ArchiveRow {catalog::CatalogKey key{};HlogPreview preview{};};
class ArchiveCatalog {
public:
    using Page=catalog::CatalogPage<ArchiveRow,HlogSource::list_capacity>;
    bool load(HlogSource& source,catalog::Sort sort,catalog::Side side=catalog::Side::all,const catalog::CatalogKey* anchor=nullptr){
        page_.begin(sort,side,anchor);close_failed_=false;
        if(!source.close()){close_failed_=true;return page_.finish(false);}
        const bool ok=source.enumerate([&](const char* name){
            ArchiveRow row{};std::strcpy(row.key.name,name);
            if(source.open(name)){
                (void)row.preview.read(source);
                if(!source.close()){close_failed_=true;return false;}
            }else if(!source.close()){close_failed_=true;return false;}
            // A complete endpoint summary is not a full-log CRC validation.
            // An invalid/missing RTC never becomes a fabricated date from a filename.
            row.key.rtc=row.preview.valid&&stamp_valid(row.preview.start);
            if(row.key.rtc){row.key.date=row.preview.start.date;row.key.time=row.preview.start.time;}
            return page_.feed(row);
        });
        return page_.finish(ok);
    }
    bool key_for(HlogSource& source,const char* name,catalog::CatalogKey& key){
        key={};std::strcpy(key.name,name);HlogPreview preview{};
        if(source.open(name)){(void)preview.read(source);}
        if(!source.close())return false;
        key.rtc=preview.valid&&stamp_valid(preview.start);if(key.rtc){key.date=preview.start.date;key.time=preview.start.time;}return true;
    }
    const Page& page()const{return page_;}
    bool close_failed()const{return close_failed_;}
private:Page page_{};bool close_failed_=false;
};
}
