import io
import math
import struct
import tempfile
import unittest
from pathlib import Path
from iq_to_snapshot import power_bars, make_snapshot, checksum

def tone(k, amplitude):
    data=[]
    for i in range(256):
        x=2*math.pi*k*i/256
        data.extend((round(amplitude*math.cos(x)),round(amplitude*math.sin(x))))
    return struct.pack("512b",*data)

class ConverterTests(unittest.TestCase):
    def test_tones(self):
        for k in (-64,0,64):
            v=power_bars(io.BytesIO(tone(k,64)))
            self.assertEqual(v[(k+128)//2],74)
            self.assertEqual(v.index(max(v)),(k+128)//2)
    def test_average(self):
        v=power_bars(io.BytesIO(tone(64,64)+bytes(512)))
        self.assertEqual(v[96],71)
    def test_bad_length(self):
        for raw in (b"",b"x",bytes(513)):
            with self.assertRaises(ValueError):
                power_bars(io.BytesIO(raw))
    def test_format(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);(root/"a.c8").write_bytes(tone(64,64))
            p={"bands":[{"start_hz":1000,"stop_hz":1500}]}
            r=[{"file":"a.c8","start_hz":1000,"stop_hz":1500,"sample_rate_hz":500,"center_hz":1250}]
            b=make_snapshot(p,r,root)
            self.assertEqual(len(b),156)
            self.assertEqual(b[:8],b"NSP1\x01\x00\x00\x00")
            self.assertEqual(b[24+96],74)
            self.assertEqual(struct.unpack("<I",b[-4:])[0],checksum(b[:-4]))
            r[0]["sample_rate_hz"]=499
            with self.assertRaises(ValueError):
                make_snapshot(p,r,root)
if __name__=="__main__":
    unittest.main()
