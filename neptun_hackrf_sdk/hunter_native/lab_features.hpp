// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace hunter_bench {
enum class Shape:uint8_t { Unknown, Narrow, Broad };
struct Feature { unsigned first, last, peak; uint8_t level; Shape shape; };
// Lab spectral morphology only. Shape is NOT a modulation classifier.
// Caller supplies a complete, validated FFT and the nominal in-band indices.
template<class Sink>
bool features(const uint8_t* bins,unsigned size,unsigned first,unsigned end,
              uint8_t threshold,Sink sink) {
    if(!bins||!size||first>=end||end>size||!threshold||threshold>=80)return false;
    for(unsigned i=0;i<size;++i)if(bins[i]>80)return false;
    unsigned i=first;
    while(i<end){
        if(bins[i]<threshold){++i;continue;}
        const unsigned start=i;
        unsigned peak=i;
        while(i<end&&bins[i]>=threshold){
            if(bins[i]>bins[peak])peak=i;
            ++i;
        }
        const unsigned width=i-start;
        const Shape shape=(start==first||i==end||bins[peak]==80)?Shape::Unknown:
                           width<=2?Shape::Narrow:Shape::Broad;
        if(!sink(Feature{start,i,peak,bins[peak],shape}))return false;
    }
    return true;
}
}
