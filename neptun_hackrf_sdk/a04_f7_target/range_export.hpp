// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_export {
template<class Sink>
bool encode_range(Sink& sink,const neptun_range::Snapshot& snap){
    const auto* p=snap.plan();const auto* bins=snap.bins();
    if(!p||!bins||!snap.bin_count())return false;
    if(!literal(sink,"NEPTUN_SPECTRUM_CSV,4\r\nbuild,A04-F7-DEV\r\nacquisition,SEQUENTIAL_NOT_SIMULTANEOUS\r\nunits,dBFS_UNCAL\r\ncal_status,UNCALIBRATED\r\nphysical_lo,UNVERIFIED\r\n")||
       !literal(sink,snap.coverage_qualified()?"coverage,QUALIFIED\r\n":"coverage,NOMINAL_UNQUALIFIED\r\n")||
       !kv(sink,"start_hz",p->low)||!kv(sink,"stop_hz",p->high)||!kv(sink,"sample_rate_hz",neptun_range::fs)||
       !kv(sink,"tile_width_hz",p->width)||!kv(sink,"tiles",p->tiles)||!kv(sink,"fft_size",neptun_range::fft_size(*p))||
       !kv(sink,"fft_bin_millihz",78125000u>>p->cfg.fft_shift)||!kv(sink,"enbw_millihz",neptun_config::enbw_millihz(p->cfg))||
       !kv(sink,"window_code",p->cfg.hann)||!kv(sink,"average_blocks",p->cfg.average)||!kv(sink,"lna_db",p->cfg.lna)||
       !kv(sink,"vga_db",p->cfg.vga)||!kv(sink,"rf_amp",p->cfg.amp)||!kv(sink,"preconfigure_delay_ms",0)||
       !kv(sink,"peak_hz",snap.peak_hz())||
       !literal(sink,"tile,bin,center_hz,nominal_hz,dbfs,first_seq,last_seq,m4_tick,limit\r\n"))return false;
    size_t total=0;
    for(unsigned i=0;i<p->tiles;++i){
        const auto* r=snap.record(i);
        if(!r||r->offset!=total||r->count>snap.bin_count()-total)return false;
        for(unsigned j=0;j<r->count;++j){
            const unsigned k=r->first_bin+j;const uint8_t v=bins[total++];
            Line l;l.u32(i);l.ch(',');l.u32(k);l.ch(',');l.s64(r->tile.center);l.ch(',');
            l.s64(neptun_range::nominal_hz(*p,r->tile,k));l.ch(',');l.power(v);l.ch(',');
            l.u32(r->first_seq);l.ch(',');l.u32(r->last_seq);l.ch(',');l.u32(r->tick);l.ch(',');
            l.str(v==0?"FLOOR":v==80?"CEILING":"NONE");l.end();
            if(!l.ok||!sink(l.data,l.len))return false;
        }
    }
    return total==snap.bin_count()&&kv(sink,"END",total);
}
}
