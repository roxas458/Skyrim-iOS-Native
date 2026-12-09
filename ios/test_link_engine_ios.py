#!/usr/bin/env python3
import unittest
from link_engine_ios import evidence_matches, symbol_set
class LinkTests(unittest.TestCase):
    def test_symbols(self):
        self.assertEqual(symbol_set("00000001 T _g_401000\n00000002 D _rt_fn_count\n"),{"_g_401000","_rt_fn_count"})
    def test_evidence(self):
        r=dict(target="arm64-apple-ios18.0",compile_complete=True,archive_verified=True,archive_sha256="a",source_inventory_sha256="b",entry_address=1,native_dispatch_entries=3)
        self.assertTrue(evidence_matches(r,"a","b",1,3))
        for key in r:
            self.assertFalse(evidence_matches({**r,key:None},"a","b",1,3))
if __name__=="__main__":
    unittest.main()
