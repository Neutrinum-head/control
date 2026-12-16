// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_export {
// Exclusive M0 export lease. The owner must block all writes until release.
// No raw pointer from DMA/IPC may be leased; only the retired private copy.
class ExportLease {
    const uint8_t* data_{};
    uint32_t generation_{},seq_{},tick_{},tile_{};
    unsigned count_{};
public:
    ExportLease()=default;
    ExportLease(const ExportLease&)=delete;
    ExportLease& operator=(const ExportLease&)=delete;
    bool active()const{return data_!=nullptr;}
    uint32_t token()const{return active()?generation_:0;}
    __attribute__((noipa)) bool acquire(const uint8_t* data,unsigned n,uint32_t seq,uint32_t tick,uint32_t tile){
        if(active()||!data||n<256||n>2048||(n&(n-1u))||!seq||generation_==UINT32_MAX)return false;
        for(unsigned k=0;k<n;++k)if(data[k]>80)return false;
        ++generation_;data_=data;count_=n;seq_=seq;tick_=tick;tile_=tile;return true;
    }
    __attribute__((noipa)) bool matches(uint32_t token,const uint8_t* data,unsigned n,uint32_t seq,uint32_t tick,uint32_t tile)const{
        return active()&&token==generation_&&data==data_&&n==count_&&seq==seq_&&tick==tick_&&tile==tile_;
    }
    void release(){data_=nullptr;}
};
// Pin groups of tile digests in trusted session RAM. During a new zoom,
// re-read only the relevant group headers from the original NSP and check
// against the pinned digest before using any member digest. No sidecar,
// heap or full-spectrum copy. FNV is noncryptographic, as in NSP1.
// This detects changes, but does not provide independent snapshot availability.
class NativeIndex {
public:
    static constexpr unsigned group_size=32,max_tiles=710,groups=(max_tiles+group_size-1)/group_size;
private:
    uint32_t pinned_[groups]{};
    uint32_t cache_[group_size]{};
    unsigned total_{},written_{},cached_{groups};
    bool sealed_{};
    static uint32_t word(uint32_t h,uint32_t v){
        for(unsigned i=0;i<4;++i){h=(h^uint8_t(v))*16777619u;v>>=8;}
        return h;
    }
    static uint32_t seed(unsigned group,unsigned count){return word(word(2166136261u,group),count);}
public:
    void reset(){total_=written_=0;sealed_=false;cached_=groups;}
    void reset_cache(){cached_=groups;}
    bool begin(unsigned count){reset();if(!count||count>max_tiles)return false;total_=count;return true;}
    unsigned count()const{return total_;}
    unsigned extent()const{return total_*4u;}
    unsigned group_count(unsigned g)const{
        if(g>=groups||g*group_size>=total_)return 0;
        const unsigned n=total_-g*group_size;return n<group_size?n:group_size;
    }
    __attribute__((noipa)) bool append(unsigned index,uint32_t digest){
        if(sealed_||index!=written_||index>=total_)return false;
        const unsigned g=index/group_size;
        if(!(index%group_size))pinned_[g]=seed(g,group_count(g));
        pinned_[g]=word(pinned_[g],digest);++written_;return true;
    }
    bool seal(){sealed_=total_&&written_==total_;return sealed_;}
    bool ready()const{return sealed_;}
    template<class ReadHeader>
    __attribute__((noipa)) bool check(unsigned index,uint32_t observed,ReadHeader read){
        if(!sealed_||index>=total_)return false;
        const unsigned g=index/group_size;
        if(cached_!=g){
            cached_=groups;
            const unsigned n=group_count(g);
            for(unsigned i=0;i<n;++i)if(!read(g*group_size+i,cache_[i]))return false;
            if(!verify(index,cache_,n,observed))return false;
            cached_=g;
        }
        return cache_[index%group_size]==observed;
    }
    __attribute__((noipa)) bool verify(unsigned index,const uint32_t* values,unsigned n,uint32_t observed)const{
        if(!sealed_||!values||index>=total_)return false;
        const unsigned g=index/group_size;
        if(n!=group_count(g))return false;
        uint32_t h=seed(g,n);
        for(unsigned i=0;i<n;++i)h=word(h,values[i]);
        return h==pinned_[g]&&observed==values[index%group_size];
    }
};
}
