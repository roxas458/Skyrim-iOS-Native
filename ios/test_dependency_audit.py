#!/usr/bin/env python3
import struct
import unittest
from boot_fixture import image
from pe_metadata import PE32
from dependency_audit import import_items, source_candidates, summarize
class AuditTests(unittest.TestCase):
    def test_named_and_ordinal(self):
        b=bytearray(image())
        self.assertEqual(import_items(PE32(b)),[("static","kernel32.dll","GetCurrentProcessId")])
        struct.pack_into("<I",b,1536+0x40,0x80000007)
        self.assertEqual(import_items(PE32(b)),[("static","kernel32.dll","#7")])
    def test_invalid_thunk(self):
        b=bytearray(image());struct.pack_into("<I",b,1536+0x40,0x7fffffff)
        with self.assertRaises(ValueError):import_items(PE32(b))
    def test_delay(self):
        b=bytearray(image())
        struct.pack_into("<II",b,0x98+96+13*8,0x2100,64)
        struct.pack_into("<8I",b,1536+0x100,1,0x2060,0,0x2050,0x2040,0,0,0)
        self.assertIn(("delay","kernel32.dll","GetCurrentProcessId"),import_items(PE32(b)))
    def test_registry(self):
        c=source_candidates()
        for name in ("GetCurrentProcessId","Direct3DCreate9","D3DXMatrixMultiply","X3DAudioCalculate","_BinkOpen@8","wsock32#1","xinput1_3#2"):
            self.assertIn(name,c)
        r=summarize([("static","steam_api.dll","SteamAPI_Init"),("static","kernel32.dll","GetProcAddress"),("static","kernel32.dll","NotARealApi")],c)
        self.assertTrue(r["dynamic_loading_detected"])
        self.assertEqual(len(r["unmatched_imports"]),1)
        self.assertFalse(r["authentication_verified"])
if __name__=="__main__":
    unittest.main()
