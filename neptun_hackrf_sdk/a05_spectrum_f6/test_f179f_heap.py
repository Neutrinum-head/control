#!/usr/bin/env python3
"""Fail closed unless exact ARM initialize_app requests at most working E bytes."""
import re,sys
from pathlib import Path
SYMBOL='_ZN2ui12external_app13neptun_ui_lab14initialize_appERNS_14NavigationViewE'
LIMIT=16760
def size(disassembly):
    parts=re.split(r'^Disassembly of section .*:\s*$',disassembly,flags=re.M)
    blocks=[p for p in parts if re.search(r'^0+ <'+re.escape(SYMBOL)+r'>:',p,re.M)]
    assert len(blocks)==1,'initialize_app disassembly missing/ambiguous'
    block=blocks[0]
    # Reserve gate follows exact argument register r0 through direct literal
    # load immediately preceding the unique operator-new relocation. Reject
    # any unrecognized compiler path, never infer from object length.
    pattern=r'^\s*([0-9a-f]+):\s+[0-9a-f]+\s+ldr\s+r0, \[pc, #\d+\]\s*; \(([0-9a-f]+) <[^>]+>\)\s*\n\s*([0-9a-f]+):\s+[0-9a-f ]+\s+bl\s+[^\n]+\n\s*\3: R_ARM_THM_CALL\s+_Znwj\s*$'
    match=re.findall(pattern,block,re.M)
    assert len(match)==1 and len(re.findall(r'R_ARM_THM_CALL\s+_Znwj\s*$',block,re.M))==1,'startup allocation argument not proven'
    load,pool,call=map(lambda x:int(x,16),match[0])
    assert call==load+2,'nonadjacent allocation argument'
    literal=re.findall(r'^\s*'+format(pool,'x')+r':\s+([0-9a-f]{8})\s+\.word\s+0x\1\s*$',block,re.M)
    assert len(literal)==1,'startup allocation literal not proven'
    return int(literal[0],16)
def gate(text):
    request=size(text)
    assert 0<request<=LIMIT,f'startup allocation {request} exceeds working F17.9e {LIMIT}'
    return request
# Exact observed ARM instruction path, with F17.9f's known 25088-byte
# allocation literal and E's 16760. The test never simulates actual free heap.
fixture=f'''Disassembly of section .text.{SYMBOL}:
00000000 <{SYMBOL}>:
   0:\tb570      \tpush\t{{r4, r5, r6, lr}}
   2:\t0004      \tmovs\tr4, r0
   4:\t4805      \tldr\tr0, [pc, #20]\t; (1c <{SYMBOL}+0x1c>)
   6:\tf7ff fffe \tbl\t0 <_Znwj>
\t\t\t6: R_ARM_THM_CALL\t_Znwj
   1c:\t00004178 \t.word\t0x00004178
'''
assert gate(fixture)==LIMIT
for bad in (fixture.replace('00004178','00006200'),fixture.replace('00004178','0000417c'),fixture.replace('ldr\tr0','ldr\tr1'),fixture.replace('_Znwj','_ZdlPv'),fixture.replace(' (1c <',' (20 <')):
    try:gate(bad)
    except AssertionError:pass
    else:raise AssertionError('heap negative accepted')
request=gate(Path(sys.argv[1]).read_text())
print(f'F17.9f-RAM startup exact machine allocation PASS: {request} <= {LIMIT}; 5 negative controls incl failed F25088')
