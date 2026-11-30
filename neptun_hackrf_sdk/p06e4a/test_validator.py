#!/usr/bin/env python3
import unittest,struct
from validate_m4_baseline import *
def ppma(image=b"\x00"*16,tag=b"PSAN",off=88):
    b=bytearray(off)
    base=CODE+len(image)
    struct.pack_into("<4I",b,0,base,base+85,3,0x1021a7a0)
    b[76:80]=tag
    struct.pack_into("<I",b,80,off)
    b.extend(image)
    b.extend(struct.pack("<I",(-sum32(b))&0xffffffff))
    return bytes(b)
def fix(b,off,val):
    b=bytearray(b)
    struct.pack_into("<I",b,off,val)
    struct.pack_into("<I",b,len(b)-4,0)
    struct.pack_into("<I",b,len(b)-4,(-sum32(b))&0xffffffff)
    return bytes(b)
class Tests(unittest.TestCase):
    def test_layout(self):
        s=dict(zip(NAMES,(RAM0,RAM1,RAM0+8192,RAM1,RAM0,RAM0+1024,RAM0+1024,RAM0+5120)))
        self.assertEqual(layout(s),(122880,8192))
        for k,v in [(NAMES[1],RAM1+4),(NAMES[2],RAM0),(NAMES[5],RAM0+512),(NAMES[3],RAM1-4)]:
            with self.subTest(k=k),self.assertRaises(ValueError):
                layout(dict(s,**{k:v}))
    def test_segments(self):
        segments([(0,0,0,100,100),(100,RAM0,100,20,4096)])
        for row in [(0,0,0,10,9),(0,RAM1,0,4,4),(0,0,LIMIT,4,4),(0,CODE,0,4,4)]:
            with self.subTest(row=row),self.assertRaises(ValueError):
                segments([row])
    def test_package(self):
        im=bytes(16)
        b=ppma(im)
        package(b,im,b"PSAN")
        for bad in [fix(b,0,CODE),fix(b,4,CODE+len(im)+84),fix(b,8,2),fix(b,12,0),fix(b,80,84),fix(b,76,0),b[:-1],b[:-4]+bytes(4)]:
            with self.subTest(bad=bad.hex()),self.assertRaises(ValueError):
                package(bad,im,b"PSAN")
        with self.assertRaises(ValueError):
            package(b,bytes([1])*16,b"PSAN")
        with self.assertRaises(ValueError):
            package(ppma(bytes(LIMIT)),bytes(LIMIT),b"PSAN")
    def test_elf_invalid(self):
        for b in [bytes(52),b"\x7fELF\x01\x01\x01"+bytes(45),b"\x7fELF"]:
            with self.assertRaises(ValueError):
                inspect_elf(b)
if __name__=="__main__":
    unittest.main(verbosity=2)
