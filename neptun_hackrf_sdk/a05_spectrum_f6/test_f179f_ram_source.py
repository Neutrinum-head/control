#!/usr/bin/env python3
"""F17.9f-RAM scope and exact reversible display/history ownership contract."""
from pathlib import Path
import subprocess
lane=Path(__file__).resolve().parent
previous='85059d1170ace43a9b7b10c40294e42c70d7d293'
def old(name):
    return subprocess.check_output(['git','-C',str(lane),'show',previous+':neptun_hackrf_sdk/a05_spectrum_f6/'+name],text=True)
m=(lane/'main.cpp').read_text();h=(lane/'waterfall_history.hpp').read_text()
base=old('main.cpp');baseh=old('waterfall_history.hpp')
# Entire application owner, device controls, archive/CSV, initialization
# and lifecycle beyond display are exactly the previous F17.9f code.
marker='class CompactButton final:public Button {'
assert m[m.index(marker):]==base[base.index(marker):]
# Only SpectrumPlot (display class) changed in main; no surrounding source changes.
begin='class SpectrumPlot final:public Widget {'
assert m[:m.index(begin)]==base[:base.index(begin)]
# Exact existing 4-bit queue and overflow behavior; only timestamp storage moves.
def normalize_history(s):
    changes=[
      ('uint32_t ticks=0,uint32_t* timestamps=nullptr)','uint32_t ticks=0)'),
      ('if(timestamps)timestamps[head_]=ticks;generation_=generation;','ticks_[head_]=ticks;generation_=generation;'),
      ('uint32_t ticks(const uint32_t* timestamps)const{return timestamps[(head_-count_)&(rows-1u)];}','uint32_t ticks()const{return ticks_[(head_-count_)&(rows-1u)];}'),
      ('    uint8_t pending_[rows][stride];\n','    uint8_t pending_[rows][stride];\n    uint32_t ticks_[rows];\n')
    ]
    for a,b in changes:
        if s.count(a)!=1:return None
        s=s.replace(a,b)
    return s
assert normalize_history(h)==baseh
def contract(source,history):
    guards=[
      'if(waterfall_.mode()==1&&!(archive_flags_&2u)){ensure_history();timestamps=render_.display.history.pending_ticks;}',
      'waterfall_.push(render_.columns,trace_.generation(),chTimeNow(),timestamps);',
      'new(static_cast<void*>(&render_.display.history)) HistoryRows;history_active_=true;',
      'write_y_=255;time_count_=0;time_step_=0;waterfall_.discard();render_valid_=false;',
      'marker_stride=9, marker_rows=(92+marker_stride-1)/marker_stride',
      'uint32_t ticks[92],pending_ticks[neptun_a05::WaterfallHistory::rows];uint8_t rows[marker_rows]',
      'static_assert(sizeof(HistoryRows)<=sizeof(GraphRuns)',
      'if(marked)std::memcpy(render_.display.history.rows[slot],line,W::stride)',
      'waterfall_.ticks(render_.display.history.pending_ticks)',
      'Color pixels[2]={col==m1?pal::success:c,col==m2?pal::success:c};',
      'write_pixels(x+int(neptun_a05::screen_begin(col)),top+int(row*2u),1,2,pixels);',
      'if(time_count_<92)++time_count_',
      'new(static_cast<void*>(&render_.display.graph)) GraphRuns{};',
      'top=oy+58,total=184;',
      'view==2?61:total',
      'if(time_count_>1&&span&&span<=600000u)',
      'i!=oldest&&step&&'
    ]
    return all(x in source for x in guards) and normalize_history(history)==baseh and not any(x in source for x in ('read_pixels(','chHeapAlloc(','scroll_set_area('))
assert contract(m,h)
for mutation in ('ensure_history();timestamps=render_.display.history.pending_ticks;', 'marker_stride=9','static_assert(sizeof(HistoryRows)<=sizeof(GraphRuns)', 'if(marked)std::memcpy(render_.display.history.rows[slot],line,W::stride)', 'waterfall_.ticks(render_.display.history.pending_ticks)', 'waterfall_.discard();','new(static_cast<void*>(&render_.display.graph)) GraphRuns{};'):
    assert not contract(m.replace(mutation,'/* removed */'),h),mutation
assert not contract(m,h.replace('if(timestamps)timestamps[head_]=ticks;',''))
assert not contract(m+'\nread_pixels();',h)
assert not contract(base,baseh),'historical oversized full-marker source must fail RAM-specific contract'
print('F17.9f-RAM protected source and union ownership PASS, 10 negatives including historical full-history code')
