#!/usr/bin/env python3
"""Retain all F17.9e independent checks, with exact intentional overlay oracle."""
from pathlib import Path
lane=Path(__file__).resolve().parent
source=(lane/'test_f179e_independent.py').read_text()
old='assert(lcd.visual(x+5,start+row*2)==expected[row][x]&&lcd.visual(x+5,start+row*2+1)==expected[row][x]);'
new='''{
            const auto marker=neptun_a05::data_column(x);
            const unsigned mc1=rp.last_m1_,mc2=rp.last_m2_;
            const bool mark=k==0&&x==neptun_a05::screen_begin(marker)&&row%9==0;
            const Color p0=mark&&marker==mc1?pal::success:expected[row][x];
            const Color p1=mark&&marker==mc2?pal::success:expected[row][x];
            assert(lcd.visual(x+5,start+row*2)==p0&&lcd.visual(x+5,start+row*2+1)==p1);
         }'''
assert source.count(old)==1
exec(compile(source.replace(old,new),str(lane/'test_f179e_independent.py'),'exec'))
