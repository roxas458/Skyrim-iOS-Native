#!/usr/bin/env python3
"""Check CALLOTHER operand validation using independently authored test operands."""
import pathlib
import sys
import unittest
from unittest.mock import Mock
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/translate"))
from emit import FnEmitter, Unsupported
class SimdEmitterTests(unittest.TestCase):
    def run_op(self,name,n,sizes):
        fake=Mock()
        fake.userops=[name]
        fake.rdU.side_effect=lambda v:"v"+str(v[1])
        fake.wr.side_effect=lambda v,expr:expr
        return FnEmitter.callother(fake,{"a":0},["unique",0,n],[["const",0,4]]+[["unique",i+1,s] for i,s in enumerate(sizes)])
    def test_sqrt(self):
        self.assertEqual(self.run_op("sqrtps",16,[16,16]),"SQRTPS(v2)")
    def test_shift(self):
        for n in (8,16):
            for count in (1,8,n):
                self.assertEqual(self.run_op("psllw",n,[n,count]),f"PSLLW(v1,v2,{n})")
    def test_pack(self):
        for n in (8,16):
            self.assertEqual(self.run_op("packssdw",n,[n,n]),f"PACKSSDW(v1,v2,{n})")
    def test_invalid_shapes(self):
        for name,n,sizes in (("sqrtps",8,[8,8]),("sqrtps",16,[16]),("psllw",16,[8,8]),("packssdw",16,[16,8])):
            with self.assertRaises(Unsupported):
                self.run_op(name,n,sizes)
if __name__=="__main__":
    unittest.main()
