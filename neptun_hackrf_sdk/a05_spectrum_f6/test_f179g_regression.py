#!/usr/bin/env python3
"""Retain all E checks, changing only intentional G geometry and OPEN label oracles."""
from pathlib import Path
lane=Path(__file__).resolve().parent
source=(lane/'test_f179e_independent.py').read_text()
changes=[
    ('mode==2?61:184','mode==2?60:184'),
    ('start=k?120:58','start=k?122:60'),
    ('t=t.replace(before,after)', '''t=t.replace(before,after);t=t.replace('assert(live.setup_button.label=="REF")','assert(live.setup_button.label=="OPEN")')''')
]
for old,new in changes:
    assert source.count(old)==1,old
    source=source.replace(old,new)
exec(compile(source,str(lane/'test_f179e_independent.py'),'exec'))
