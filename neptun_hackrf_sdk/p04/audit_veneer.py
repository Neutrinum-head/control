#!/usr/bin/env python3
"""Read-only ARM ELF32 audit of veneer reordering in P03A, no extra packages."""
import struct, pathlib, collections, json, hashlib, sys
from dataclasses import dataclass
U32=lambda b,o:struct.unpack_from('<I',b,o)[0]
PREFIX=bytes.fromhex('01b40248844601bc604700bf')
class ELF:
 def __init__(self,path):
  self.b=pathlib.Path(path).read_bytes(); h=struct.unpack_from('<16sHHIIIIIHHHHHH',self.b)
  assert h[0][:6]==b'\x7fELF\x01\x01' and h[2]==40
  off=h[6]; es,n,si=h[-3:]; self.sh=[struct.unpack_from('<10I',self.b,off+i*es) for i in range(n)]
  def cstr(b,i): return b[i:].split(b'\0',1)[0].decode('utf8',errors='replace')
  names=self.data(si);self.names=[cstr(names,s[0]) for s in self.sh];self.idx={n:i for i,n in enumerate(self.names)}
  sym=self.idx['.symtab']; st=self.data(self.sh[sym][6]); self.syms=[]
  for name,val,size,info,other,ndx in struct.iter_unpack('<IIIBBH',self.data(sym)):
   self.syms.append((cstr(st,name),val,size,info,ndx))
 def data(self,i):
  s=self.sh[i];return self.b[s[4]:s[4]+s[5]] if s[1]!=8 else b''
 def sec(self,n):
  i=self.idx[n];return self.sh[i][3],self.data(i),i
 def rel(self,n):
  return [(o,info&255,self.syms[info>>8]) for o,info in struct.iter_unpack('<II',self.data(self.idx['.rel'+n]))]
 def veneers(self,n):
  base,raw,i=self.sec(n);v={}
  for name,addr,size,info,ndx in self.syms:
   if ndx==i and name.endswith('_veneer') and info&15==2:
    o=(addr&~1)-base; body=raw[o:o+size]
    if size!=16 or body[:12]!=PREFIX: raise ValueError(f'unrecognized veneer {name}: {body.hex()}')
    v[o]=(name,U32(body,12))
  return v

def bltarget(raw,o,base):
 a,b=struct.unpack_from('<HH',raw,o)
 if a&0xf800!=0xf000 or b&0xd000!=0xd000: raise ValueError(f'not Thumb BL at {base+o:x}')
 s=(a>>10)&1;j1=(b>>13)&1;j2=(b>>11)&1;i1=1^(j1^s);i2=1^(j2^s)
 imm=(s<<24)|(i1<<23)|(i2<<22)|((a&1023)<<12)|((b&2047)<<1)
 if s:imm-=1<<25
 return (base+o+4+imm)&0xffffffff

def inspect(e,n):
 base,raw,idx=e.sec(n); v=e.veneers(n); norm=bytearray(raw); calls={}; issues=[]; rel=e.rel(n); ab=[]
 for addr,t,s in rel:
  o=addr-base; name,sv,ss,inf,si=s
  if t==10:
   dest=bltarget(raw,o,base); ve=v.get(dest-base); actual=(ve[1]&~1) if ve else dest
   if actual!=(sv&~1):issues.append({'offset':hex(o),'expected':hex(sv),'actual':hex(actual)})
   calls[o]=(name,actual, bool(ve));norm[o:o+4]=b'\0'*4
  elif t==2: ab.append((o,U32(raw,o),name,sv,si))
 for o in v:norm[o:o+16]=b'\0'*16
 return base,raw,norm,v,calls,issues,ab

def compare(a,b,n):
 x,y=inspect(a,n),inspect(b,n)
 base,ra,na,va,ca,ia,aa=x; bb,rb,nb,vb,cb,ib,ab=y
 delta=[i for i,(p,q) in enumerate(zip(ra,rb)) if p!=q]; residual=[i for i,(p,q) in enumerate(zip(na,nb)) if p!=q]
 return {'section':n,'size':len(ra),'size_equal':len(ra)==len(rb),'vma_equal':base==bb,'raw_different_bytes':len(delta),'veneer_count':len(va),'veneer_targets_equal':collections.Counter(va.values())==collections.Counter(vb.values()),'veneer_positions_changed':sum(va.get(k)!=vb.get(k) for k in va.keys()|vb.keys()),'veneer_slots_equal':va.keys()==vb.keys(),'call_count':len(ca),'call_targets_equal':ca==cb,'call_issues':ia+ib,'remaining_different_bytes':len(residual),'remaining_offsets':[hex(i) for i in residual[:40]],'pass':base==bb and len(ra)==len(rb) and va.keys()==vb.keys() and collections.Counter(va.values())==collections.Counter(vb.values()) and ca==cb and not(ia or ib or residual)}
if __name__=='__main__':
 a,b=map(ELF,sys.argv[1:3]); r=[compare(a,b,'.external_app_'+n) for n in ['calculator','font_viewer','mcu_temperature','spec_an','stopwatch']]
 print(json.dumps(r,indent=2));sys.exit(0 if all(x['pass'] for x in r) else 1)
