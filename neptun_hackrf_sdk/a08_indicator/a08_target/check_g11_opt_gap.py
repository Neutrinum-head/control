#!/usr/bin/env python3
"""Exercise actual D12 and candidate selectors over live, preview and ZERO transitions."""
from pathlib import Path
import subprocess
import tempfile

t = Path(__file__).resolve().parent
root = t.parents[2]
f = t / "native_root.cpp"
base = "a864342cb08587662a881f0707645c3bbba663d9"
previous = subprocess.check_output(["git", "show", base + ":" +
    f.relative_to(root).as_posix()], cwd=root).decode()


def selectors(src):
    def cut(start, end):
        pos = src.index(start)
        return src[pos:src.index(end, pos)]
    return (cut("size_t rx_count()const{return preview_&&!zero_", "    bool source_ready()") +
            cut("const pe::Entry& rx_entry(size_t j)", "    ChannelRuntime& rx_state(size_t j)").rsplit("#if !defined(NEPTUN_RF_CAL_ROLE)", 1)[0] +
            cut("size_t enabled_from(size_t j)", "    __attribute__((noipa)) bool reset_gain") +
            cut("static unsigned first_pending(unsigned start", "    __attribute__((noipa)) uint32_t reuse_analog"))


source = r"""
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include "rx_cycle.hpp"
using std::size_t;
namespace rc=neptun_indicator::rx_cycle;
namespace pe { struct Entry {bool enabled{};}; }
struct Fixture {
    struct Zero {
        enum Phase {Idle,Collect,Other} state=Idle;
        uint8_t remaining{};
        bool active() const {return state!=Idle;}
    } zero_;
    struct {size_t count{};} active_;
    bool preview_{};
    const pe::Entry* rx_entries_{};
};
struct Old:Fixture {
#include "prior.inc"
};
struct Candidate:Fixture {
#include "candidate.inc"
};
int main(){
    Old a;
    Candidate b;
    pe::Entry entries[6]{};
    unsigned pairs=0;
    for(unsigned n=1;n<=6;++n)for(unsigned preview=0;preview<=1;++preview)
    for(unsigned state=0;state<=2;++state)for(unsigned remaining=0;remaining<64;++remaining)
    for(unsigned mask=0;mask<(1u<<n);++mask){
        a.active_.count=b.active_.count=n;
        a.preview_=b.preview_=preview;
        a.zero_.state=b.zero_.state=Fixture::Zero::Phase(state);
        a.zero_.remaining=b.zero_.remaining=uint8_t(remaining);
        // A preview must short-circuit before reading any profile channel.
        a.rx_entries_=b.rx_entries_=preview?nullptr:entries;
        for(unsigned j=0;j<n;++j)entries[j].enabled=mask&(1u<<j);
        const auto count=a.rx_count();
        assert(count==b.rx_count());
        for(unsigned start=0;start<count;++start){
            assert(a.rx_enabled(start)==b.rx_enabled(start));
            const auto x=a.enabled_from(start),y=b.enabled_from(start);
            assert(x==y);
            unsigned expected=start;
            for(unsigned k=0;k<count;++k){
                const auto j=(start+k)%count;
                if(state==1?bool(remaining&(1u<<j)):(preview||entries[j].enabled)){
                    expected=j;
                    break;
                }
                if(state==1)expected=count;
            }
            assert(y==expected);
            ++pairs;
        }
    }
    std::printf("D13_GAP_SELECTION_PASS pairs=%u\n",pairs);
}
"""
with tempfile.TemporaryDirectory(prefix="g11-gap-") as tmp:
    p = Path(tmp)
    (p/"prior.inc").write_text(selectors(previous))
    (p/"candidate.inc").write_text(selectors(f.read_text(encoding="utf8")))
    (p/"test.cpp").write_text(source)
    for flags in (["-O2"], ["-O1","-fsanitize=undefined","-fno-sanitize-recover=all"]):
        exe = p/"gap"
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",*flags,
                        "-I"+str(t),str(p/"test.cpp"),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
