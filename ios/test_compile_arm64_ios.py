#!/usr/bin/env python3
"""Independent Mach-O parser fixtures; no Apple SDK required."""
import pathlib
import struct
import tempfile
import unittest
from compile_arm64_ios import macho_ios_object, MIN_OS

def make(platform=2, cpu=0x0100000c, kind=1, minos=MIN_OS, command=0x32):
    return struct.pack("<8I",0xfeedfacf,cpu,0,kind,1,24,0,0)+struct.pack("<6I",command,24,platform,minos,MIN_OS,0)

class FormatTests(unittest.TestCase):
    def test_device(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/"test.o"
            for data,expected in [(make(),True),(make(platform=7),False),(make(platform=1),False),
                                  (make(cpu=0x01000007),False),(make(kind=2),False),
                                  (make(minos=17<<16),False),(make(command=0x99),False),
                                  (make()[:-1],False),(b"\x7fELF"+bytes(60),False)]:
                p.write_bytes(data)
                self.assertEqual(macho_ios_object(p),expected)
if __name__=="__main__":
    unittest.main()
