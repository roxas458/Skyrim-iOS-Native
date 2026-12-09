#!/usr/bin/env python3
"""Read-only synthetic PE metadata tests; no proprietary inputs."""
import pathlib
import struct
import tempfile
from recompile_engine import inspect, validate_static_input, headless_command

def fixture(name=b".text",machine=0x14c,version=(1,9,32,0),
            dll=None,bad_import=False,entry_flags=0x60000020):
    b=bytearray(2048)
    b[:2]=b"MZ"
    struct.pack_into("<I",b,0x3c,0x80)
    b[0x80:0x84]=b"PE\0\0"
    struct.pack_into("<HH",b,0x84,machine,1)
    struct.pack_into("<H",b,0x94,224)
    opt=0x98
    struct.pack_into("<H",b,opt,0x10b)
    struct.pack_into("<I",b,opt+16,0x1000)
    struct.pack_into("<I",b,opt+28,0x400000)
    struct.pack_into("<II",b,opt+56,0x2000,512)
    struct.pack_into("<I",b,opt+92,16)
    o=opt+224
    b[o:o+len(name)]=name
    struct.pack_into("<4I",b,o+8,1536,0x1000,1536,512)
    struct.pack_into("<I",b,o+36,entry_flags)
    if dll:
        struct.pack_into("<II",b,opt+104,0x1100,40 if not bad_import else 20)
        struct.pack_into("<5I",b,768,0,0,0,0x1140,0x1160)
        b[832:832+len(dll)+1]=dll.encode("ascii")+b"\0"
    if version is not None:
        # A minimal, independently authored PE version resource.
        struct.pack_into("<II",b,opt+112,0x1200,256)
        root=1024
        for rel,key,ptr in ((0,16,0x80000018),(24,1,0x80000030),(48,1033,72)):
            struct.pack_into("<H",b,root+rel+14,1)
            struct.pack_into("<II",b,root+rel+16,key,ptr)
        struct.pack_into("<4I",b,root+72,0x1260,92,0,0)
        pos=root+96
        struct.pack_into("<HHH",b,pos,92,52,0)
        key="VS_VERSION_INFO\0".encode("utf-16le")
        b[pos+6:pos+6+len(key)]=key
        a,c,d,e=version
        ms=(a<<16)|c
        ls=(d<<16)|e
        struct.pack_into("<6I",b,pos+40,0xfeef04bd,0x10000,ms,ls,ms,ls)
    return b

with tempfile.TemporaryDirectory() as tmp:
    exe=pathlib.Path(tmp)/"TESV.exe"
    def review(data):
        exe.write_bytes(data)
        result=inspect(exe)
        assert exe.read_bytes()==data
        assert not result["generation_approved"] and not result["game_build_ready"]
        assert not result["authentication_verified"] and not result["exact_build_verified"]
        return result
    report=review(fixture(dll="KERNEL32.dll"))
    assert report["analysis_candidate"] and report["fixed_file_version"]=="1.9.32.0"
    assert report["static_import_dlls"]==["kernel32.dll"]
    report=review(fixture(b".bind",dll="Steam_API.dll"))
    assert not report["analysis_candidate"]
    assert "known_protection_or_packer_section" in report["blockers"]
    assert "ordinary_steam_authentication_not_validated_on_ios" in report["blockers"]
    steam=review(fixture(dll="steam_api.dll"))
    assert steam["steam_imports_detected"] and steam["static_translation_candidate"]
    assert not steam["analysis_candidate"]
    assert "ordinary_steam_authentication_not_validated_on_ios" in review(fixture(dll="steam_api.dll"))["blockers"]
    assert "unexpected_file_version" in review(fixture(version=(1,6,1179,0)))["blockers"]
    assert "file_version_unverified" in review(fixture(version=None))["blockers"]
    assert "malformed_import_metadata" in review(fixture(dll="kernel32.dll",bad_import=True))["blockers"]
    assert "entry_not_in_file_backed_executable_section" in review(fixture(entry_flags=0x40000040))["blockers"]
    malformed=fixture()
    struct.pack_into("<I",malformed,1024+20,0x800000ff)
    assert "malformed_version_metadata" in review(malformed)["blockers"]
    try: review(fixture(machine=0x8664))
    except ValueError: pass
    else: raise AssertionError("x64 accepted")
    import hashlib
    root=pathlib.Path(tmp)
    ref=root/"reference"
    candidate=root/"candidate"
    ref.mkdir();candidate.mkdir()
    original=bytes(fixture(dll="steam_api.dll"))
    dll=bytearray(fixture())
    struct.pack_into("<H",dll,0x80+22,0x2102)
    for folder in (candidate,ref):
        (folder/"TESV.exe").write_bytes(original)
        (folder/"steam_api.dll").write_bytes(dll)
    expected=hashlib.sha256(original).hexdigest()
    report=validate_static_input(candidate/"TESV.exe",ref,expected)
    assert report["static_translation_only"] and not report["authentication_verified"]
    assert not report["game_build_ready"] and not report["generation_approved"]
    (ref/"TESV.exe").write_bytes(bytes(fixture(b".bind",dll="steam_api.dll")))
    try: validate_static_input(candidate/"TESV.exe",ref,expected)
    except ValueError: pass
    else: raise AssertionError("Mismatching original reference accepted")
    command=headless_command(root/"Ghidra folder"/"analyzeHeadless.bat",["path with spaces"],windows=True)
    assert '"path with spaces"' in command and "/v:off /s /c" in command
    try: headless_command(root/"analyzeHeadless.bat",["bad%path"],windows=True)
    except ValueError: pass
    else: raise AssertionError("Unsafe batch argument accepted")
print("PASS: PE version, import inventory, protection/authentication gates, malformed data and read-only review")
