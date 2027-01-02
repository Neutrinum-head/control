// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "hlog_fat_source.hpp"
#include "hlog_browser.hpp"
#include "hlog_catalog.hpp"
namespace ui::external_app::neptun_ui_lab {
namespace catalog=neptun::hlog;
struct ArchiveRow {catalog::CatalogKey key{};HlogPreview preview{};bool marked=false;};
class ArchiveCatalog {
public:
    using Page=catalog::CatalogPage<ArchiveRow,HlogSource::list_capacity>;
    unsigned list=0; // LOG, marked LOG, TRASH
    bool load(HlogSource& source,catalog::Sort sort,catalog::Side side=catalog::Side::all,const catalog::CatalogKey* anchor=nullptr){
        page_.begin(sort,side,anchor);close_failed_=false;
        if(!source.close()){close_failed_=true;return page_.finish(false);}
        const bool ok=source.enumerate([&](const char* name){
            ArchiveRow row{};std::strcpy(row.key.name,name);
            const bool trash=list==2;
            if(source.open(name,trash)){
                (void)row.preview.read(source);
                if(!source.close()){close_failed_=true;return false;}
            }else if(!source.close()){close_failed_=true;return false;}
            // A complete endpoint summary is not a full-log CRC validation.
            // An invalid/missing RTC never becomes a fabricated date from a filename.
            row.key.rtc=row.preview.valid&&stamp_valid(row.preview.start);
            if(row.key.rtc){row.key.date=row.preview.start.date;row.key.time=row.preview.start.time;}
            return page_.feed(row);
        },list);
        if(!page_.finish(ok))return false;
        // Read metadata only for visible leaves. A missing/corrupt marker
        // never hides the underlying LOG. Mutations revalidate the identity.
        for(unsigned i=0;i<page_.count();++i){
            auto& row=page_.mutable_row(i);
            fac::Entry e{};
            row.marked=source.tag(row.key.name,e)&&(e.flags&25u)==(list==2?17u:1u);
            if(list==1&&!row.marked)return page_.finish(false);
        }
        return true;
    }
    void flip(unsigned i){auto& r=page_.mutable_row(i);r.marked=!r.marked;}
    const Page& page()const{return page_;}
    bool close_failed()const{return close_failed_;}
private:Page page_{};bool close_failed_=false;
};
}
