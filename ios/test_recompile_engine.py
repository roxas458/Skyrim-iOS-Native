#!/usr/bin/env python3
"""Review-only synthetic PE header tests; no proprietary inputs."""
import pathlib
import struct
import tempfile
from recompile_engine import inspect

def fixture(name=b".text",machine=0x14c):
    b=bytearray(1024)
    b[:2]=b"MZ"
    struct.pack_into("<I",b,0x3c,0x80)
    b[0x80:0x84]=b"PE\0\0"
    struct.pack_into("<HH",b,0x84,machine,1)
    struct.pack_into("<H",b,0x94,224)
    opt=0x98
    struct.pack_into("<H",b,opt,0x10b)
    struct.pack_into("<I",b,opt+16,0x1000)
    struct.pack_into("<I",b,opt+28,0x400000)
    o=opt+224
    b[o:o+len(name)]=name
    struct.pack_into("<4I",b,o+8,512,0x1000,512,512)
    return b

with tempfile.TemporaryDirectory() as tmp:
    exe=pathlib.Path(tmp)/"TESV.exe"
    exe.write_bytes(fixture())
    report=inspect(exe)
    assert report["analysis_candidate"] and not report["generation_approved"]
    exe.write_bytes(fixture(b".bind"))
    report=inspect(exe)
    assert not report["analysis_candidate"] and "known_protection_or_packer_section" in report["blockers"]
    exe.write_bytes(fixture(machine=0x8664))
    try: inspect(exe)
    except ValueError: pass
    else: raise AssertionError("x64 accepted")
print("PASS: PE review, known-protection rejection and architecture rejection")
