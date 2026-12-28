#!/usr/bin/env python3
"""Exact protected-source comparison and independent F17.9f display contract."""
from pathlib import Path
import subprocess
from collections import Counter
lane=Path(__file__).resolve().parent
base='0dd00cfccb514fafc1b7a20e06f418dd79515c36'
def original(name):
    return subprocess.check_output(['git','-C',str(lane),'show',base+':neptun_hackrf_sdk/a05_spectrum_f6/'+name],text=True)
m=(lane/'main.cpp').read_text()
h=(lane/'waterfall_history.hpp').read_text()
old=original('main.cpp')
oldh=original('waterfall_history.hpp')
tail='M4LabView::M4LabView(NavigationView& nav)'
allowed_changes=[
 ('    if(!open)view_button.set_text("VIEW");\n',''),
 ('F17.9f SET RBW','F17.9e SET RBW'),
 ('draw_text(p,x,y,label,l.data,l.len);','p.draw_string(Point{x,y},label,std::string_view{l.data,l.len});'),
 ('draw_literal(p,Point{left,top},label,neptun_a05::setup_label(i));','p.draw_string(Point{left,top},label,local_view(neptun_a05::setup_label(i)));'),
 ('fill_rect(p,vx,top,vw,16,pal::selection);','p.fill_rectangle(Rect{vx,top,vw,16},pal::selection);'),
 ('draw_text(p,vx,top,selected?active:value,l.data,l.len);','p.draw_string(Point{vx,top},selected?active:value,std::string_view{l.data,l.len});')
]
def protected(source):
    t=source[source.index(tail):]
    for new,prior in allowed_changes:
        if t.count(new)!=1:return False
        t=t.replace(new,prior)
    if t!=old[old.index(tail):]:return False
    # M4LabView data members have been reordered for smaller instruction offsets,
    # without changing their types, initializers, declarations or counts.
    marker='class M4LabView final : public View {'
    def lines(x):return Counter(line.strip() for line in x.split(marker,1)[1].split(tail,1)[0].splitlines() if line.strip() and not line.strip().startswith("//"))
    return lines(source)==lines(old)
assert protected(m)
assert not protected(m.replace('void M4LabView::finish_live(){','void M4LabView::finish_live(){return;'))
assert not protected(m.replace('uint8_t saved_lna_{0}','uint8_t saved_lna_{1}'))
def display(source,history):
    checks=[
      'if(trace_.complete())waterfall_.push(render_.columns,trace_.generation(),chTimeNow());',
      'uint8_t rows[92][neptun_a05::WaterfallHistory::stride]',
      'union DisplayRows {GraphRuns graph;HistoryRows history;',
      'new(static_cast<void*>(&render_.display.history)) HistoryRows;',
      'new(static_cast<void*>(&render_.display.graph)) GraphRuns{};',
      'std::memcpy(render_.display.history.rows[last/2],line,W::stride)',
      'waterfall_ticks_[last/2]=waterfall_.ticks()',
      'if(time_count_<92)++time_count_',
      'col==m1||(col==m2&&!(row&2u))',
      'sample(render_.display.history.rows[row],col)',
      'write_pixels(x+int(neptun_a05::screen_begin(col)),top,1,184,render_.column_buf)',
      'last_m1_,last_m2_,m1,m2',
      'if(time_count_>1&&span&&span<=600000u)',
      'i!=oldest&&step&&',
      'if(!open)view_button.set_text("VIEW");',
      'write_y_=255;time_count_=0;time_step_=0;waterfall_.discard();render_valid_=false;'
    ]
    return all(s in source for s in checks) and all(s in history for s in ['ticks_[head_]=ticks;', 'ticks_[(head_-count_)&(rows-1u)]','static constexpr unsigned rows=32,width=neptun_khz::columns, stride=(width+1)/2;']) and not any(s in source for s in ['read_pixels(', 'chHeapAlloc(', 'scroll_set_area(', 'scroll_enable('])
assert display(m,h)
for token in ['std::memcpy(render_.display.history.rows[last/2],line,W::stride)','if(time_count_<92)++time_count_','col==m1||(col==m2&&!(row&2u))','if(time_count_>1&&span&&span<=600000u)','if(!open)view_button.set_text("VIEW");']:
    assert not display(m.replace(token,'/* omitted */'),h)
assert not display(m,h.replace('ticks_[head_]=ticks;',''))
assert not display(m+'\nread_pixels();',h)
# Quantization and pending row retention stay exact, timestamps merely accompany rows.
line='const unsigned v=p.valid&&p.generation==generation&&p.level<=80?1u+unsigned(p.level)*14u/80u:0u;'
assert m.count('run_image(')==old.count('run_image(')
assert line in oldh and line in h
print('F17.9f source PASS: exact protected M4LabView declarations and implementation, display contract + 9 negative controls')
