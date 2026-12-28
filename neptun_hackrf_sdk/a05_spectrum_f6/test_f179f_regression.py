#!/usr/bin/env python3
"""Retain all F17.9e independent checks, with exact intentional overlay oracle."""
from pathlib import Path
lane=Path(__file__).resolve().parent
source=(lane/'test_f179e_independent.py').read_text()
old='assert(lcd.visual(x+5,start+row*2)==expected[row][x]&&lcd.visual(x+5,start+row*2+1)==expected[row][x]);'
new='''{
            const auto marker=neptun_a05::data_column(x);
            const unsigned mc1=rp.last_m1_,mc2=rp.last_m2_;
            const bool mark=k==0&&x==neptun_a05::screen_begin(marker)&&
                  (marker==mc1||(marker==mc2&&!(row&2u)));
            const Color expected_color=mark?pal::success:expected[row][x];
            assert(lcd.visual(x+5,start+row*2)==expected_color&&lcd.visual(x+5,start+row*2+1)==expected_color);
         }'''
assert source.count(old)==1
exec(compile(source.replace(old,new),str(lane/'test_f179e_independent.py'),'exec'))
