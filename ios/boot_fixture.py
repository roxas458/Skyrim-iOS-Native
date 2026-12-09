#!/usr/bin/env python3
"""Independent synthetic PE32 fixture; never contains TESV.exe or game assets."""
import argparse
import pathlib
import struct
from pe_metadata import PE32

def image():
    # 512-byte headers, 1024-byte .text, 512-byte .idata.
    b=bytearray(2048)
    b[:2]=b"MZ"
    struct.pack_into("<I",b,0x3c,0x80)
    b[0x80:0x84]=b"PE\0\0"
    struct.pack_into("<HHIIIHH",b,0x84,0x14c,2,0,0,0,224,0x0102)
    opt=0x98
    struct.pack_into("<H",b,opt,0x10b)
    struct.pack_into("<I",b,opt+16,0x1000)
    struct.pack_into("<I",b,opt+20,0x1000)
    struct.pack_into("<I",b,opt+24,0x2000)
    struct.pack_into("<III",b,opt+28,0x400000,0x1000,0x200)
    struct.pack_into("<II",b,opt+56,0x3000,512)
    struct.pack_into("<H",b,opt+68,3)
    struct.pack_into("<I",b,opt+92,16)
    struct.pack_into("<II",b,opt+104,0x2000,40)
    for i,(name,va,rp,length,flags) in enumerate(((b".text",0x1000,512,1024,0x60000020),
                                          (b".idata",0x2000,1536,512,0xc0000040))):
        o=opt+224+40*i
        b[o:o+len(name)]=name
        struct.pack_into("<4I",b,o+8,length,va,length,rp)
        struct.pack_into("<I",b,o+36,flags)
    # x86 equivalents of the public, authored P-code arithmetic fixture.
    b[512:523]=bytes.fromhex("8b44240403442408c20800")
    memory=bytes.fromhex("8b4424048b4c240833018901c20800")
    multiply=bytes.fromhex("8b4424040faf442408c20800")
    b[512+0x100:512+0x100+len(memory)]=memory
    b[512+0x200:512+0x200+len(multiply)]=multiply
    struct.pack_into("<I",b,512+0x300,0x534b5952)
    # One real Win32 import plus null descriptor, ILT, IAT, name.
    struct.pack_into("<5I",b,1536,0x2040,0,0,0x2060,0x2050)
    struct.pack_into("<2I",b,1536+0x40,0x2080,0)
    struct.pack_into("<2I",b,1536+0x50,0x2080,0)
    b[1536+0x60:1536+0x60+13]=b"kernel32.dll\0"
    name=b"\0\0GetCurrentProcessId\0"
    b[1536+0x80:1536+0x80+len(name)]=name
    data=bytes(b)
    pe=PE32(data)
    if pe.entry!=0x1000 or pe.base!=0x400000 or pe.imports()!=["kernel32.dll"]:
        raise ValueError("Invalid synthetic boot image")
    return data

def write_header(path):
    data=image()
    rows=[",".join(f"0x{x:02x}" for x in data[i:i+16]) for i in range(0,len(data),16)]
    path.write_text("#pragma once\nstatic const unsigned char fnv_boot_fixture_bytes[]={\n"+
                    ",\n".join(rows)+"\n};\n",encoding="ascii")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--header",required=True,type=pathlib.Path)
    write_header(p.parse_args().header)
    print("PASS: generated synthetic PE32 with one Win32 import")
