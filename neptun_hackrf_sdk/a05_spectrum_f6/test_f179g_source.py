#!/usr/bin/env python3
"""Exact protected F17.9f-RAM source and new dedicated-ruler contract."""
from pathlib import Path
import subprocess
lane=Path(__file__).resolve().parent
previous='54985b8287dc99aa41f33648da3641999b1b708e'
def old(name):
    return subprocess.check_output(['git','-C',str(lane),'show',previous+':neptun_hackrf_sdk/a05_spectrum_f6/'+name],text=True)
m=(lane/'main.cpp').read_text();h=(lane/'waterfall_history.hpp').read_text()
base=old('main.cpp');baseh=old('waterfall_history.hpp')
marker='class CompactButton final:public Button {'
begin='class SpectrumPlot final:public Widget {'
def protected(source):
    # Only two presentation labels and release title change in M4LabView;
    # every storage action, RF/DSP/IPC path, owner declaration and ABI stays exact.
    t=source[source.index(marker):]
    for a,b in [('open?"OPEN":"SET"','open?(live_running_?"REF":"OPEN"):"SET"'),
                ('n==csv_off?"OFF":"OPEN"','n==csv_off?"OFF":live_running_?"REF":"OPEN"'),
                ('F17.9g SET RBW','F17.9f SET RBW')]:
        if t.count(a)!=1:return False
        t=t.replace(a,b)
    return t==base[base.index(marker):] and source[:source.index(begin)]==base[:base.index(begin)]
assert protected(m) and h==baseh
assert not protected(m.replace('open?"OPEN":"SET"','open?"REF":"SET"'))
assert not protected(m.replace('archive_menu(false);csv_auto_=2;','archive_menu(false);csv_auto_=0;'))
def contract(source):
    guards=[
      'set_parent_rect({4,0,236,276})',
      'r.width()!=236||r.height()!=276',
      'const int h=view==2?60:total;',
      'const int wf_top=view==1?top+2:top+h+4,wf_h=view==1?184:122;',
      'if(full&&view!=1)p.draw_rectangle',
      'paint_ruler(p,x,top-4,m1,m2);',
      'paint_ruler(p,x,top+h,m1,m2);',
      'fill_rect(p,x,y,230,4,pal::bg);',
      'tick<=230;tick+=46',
      'fill_rect(p,x+int(a),y,4,overlap?2:4,pal::success)',
      'fill_rect(p,x+int(b),y+(overlap?2:0),4,overlap?2:4,pal::danger)',
      'fill_rect(p,x,y,4,neptun_a05::WaterfallHistory::row_height,ink)',
      'struct HistoryRows {uint32_t ticks[92],pending_ticks[neptun_a05::WaterfallHistory::rows];};',
      'static_assert(sizeof(HistoryRows)<=sizeof(GraphRuns)',
      'waterfall_.ticks(render_.display.history.pending_ticks)',
      'write_pixels(x,top+int(last),neptun_a05::screen_width,W::row_height,render_.column_buf,W::row_height)',
      'if(time_count_>1&&span&&span<=600000u)',
      'i!=oldest&&step&&',
      'if(waterfall_.mode()==1&&!(archive_flags_&2u)){ensure_history();timestamps=render_.display.history.pending_ticks;}',
      'write_y_=255;time_count_=0;time_step_=0;waterfall_.discard();render_valid_=false;',
      'new(static_cast<void*>(&render_.display.graph)) GraphRuns{};',
      'ordinal>=6&&ordinal<9&&waterfall_.mode()&&!(archive_flags_&2u)?4u:0u'
    ]
    return all(x in source for x in guards) and not any(x in source for x in ('read_pixels(','chHeapAlloc(','scroll_set_area(','restore_waterfall_marker','marker_stride=','history.rows['))
assert contract(m)
for mutation in ['paint_ruler(p,x,top-4,m1,m2);','paint_ruler(p,x,top+h,m1,m2);','if(full&&view!=1)p.draw_rectangle','const int wf_top=view==1?top+2:top+h+4,wf_h=view==1?184:122;', 'fill_rect(p,x,y,4,neptun_a05::WaterfallHistory::row_height,ink)','struct HistoryRows {uint32_t ticks[92],pending_ticks[neptun_a05::WaterfallHistory::rows];};','ordinal>=6&&ordinal<9&&waterfall_.mode()&&!(archive_flags_&2u)?4u:0u']:
    assert not contract(m.replace(mutation,'/* removed */')),mutation
assert not contract(base) and not contract(m+'\nread_pixels();')
print('F17.9g dedicated ruler source contract PASS, exact non-display code and queue preserved, 11 negatives')
