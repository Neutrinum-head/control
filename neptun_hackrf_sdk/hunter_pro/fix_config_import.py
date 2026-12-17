#!/usr/bin/env python3
"""HP03 F2: replace unavailable config wrapper with pinned SDK transport.
Only modify the exact extracted HP03 owner header. Preserve original archive.
"""
import hashlib
import sys
from pathlib import Path

def require(ok, msg):
    if not ok:
        raise SystemExit(msg)

require(len(sys.argv)==2,"expected owner header")
p=Path(sys.argv[1])
raw=p.read_bytes()
require(hashlib.sha256(raw).hexdigest()=="55a2fac4aa2826a87a083421eac1238e691cb925220348edc4010d00a061a4f2","unexpected HP03 original owner")
edits=[
    (b'#include "ch.h"',b'#include "ch.h"\n#include "lpc43xx_cpp.hpp"'),
    (b'if(!owned_||sent_||!shared_memory.baseband_ready)return false;',
     b'if(!owned_||sent_||!shared_memory.baseband_ready||shared_memory.baseband_message||shared_memory.m4_panic_msg[0])return false;'),
    (b'        baseband::set_spec_an_config(config);',
     b'''        // Match the pinned Mayhem baseband_api.cpp send_message transport.
        // Single M0 owner, synchronous acknowledgement by EventDispatcher.
        // Do not return while M4 may still reference the stack message.
        barrier();
        shared_memory.baseband_message=&config;
        barrier();
        lpc43xx::creg::m0apptxevent::assert_event();
        uint32_t remaining=200000000u; // same PRALINE iteration bound as SDK
        while(shared_memory.baseband_message){
            if(--remaining==0||shared_memory.m4_panic_msg[0]){
                chDbgPanic("HP03 config timeout");
                for(;;){} // fail-stop even if panic unexpectedly returns
            }
        }''')
]
for old,new in edits:
    require(raw.count(old)==1,"owner patch anchor mismatch")
    raw=raw.replace(old,new)
require(b'baseband::set_spec_an_config(' not in raw,"unavailable wrapper remains")
p.write_bytes(raw)
print("HP03_F2_OWNER_SHA256",hashlib.sha256(raw).hexdigest())
