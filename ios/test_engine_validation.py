#!/usr/bin/env python3
"""Synthetic local dependency and reference checks; no game inputs."""
import hashlib
import pathlib
import struct
import tempfile
from boot_fixture import image
from engine_validation import dependency_check,reference_compare

exe=image()
dll=bytearray(exe)
struct.pack_into("<H",dll,0x80+22,0x2102)
dll=bytes(dll)
with tempfile.TemporaryDirectory() as tmp:
    root=pathlib.Path(tmp)/"candidate"
    ref=pathlib.Path(tmp)/"original"
    root.mkdir();ref.mkdir()
    required=["binkw32.dll","steam_api.dll"]
    (root/"TESV.exe").write_bytes(exe)
    (ref/"TESV.exe").write_bytes(exe)
    (root/"binkw32.dll").write_bytes(dll)
    (ref/"binkw32.dll").write_bytes(dll)
    report=dependency_check(root,required)
    assert report["files"]["steam_api.dll"]["state"]=="missing"
    assert not report["local_dll_headers_passed"]
    (root/"steam_api.dll").write_bytes(exe)
    assert dependency_check(root,required)["files"]["steam_api.dll"]["state"]=="invalid"
    (root/"steam_api.dll").write_bytes(dll)
    (ref/"steam_api.dll").write_bytes(dll)
    report=dependency_check(root,required)
    assert report["local_dll_headers_passed"]
    assert not report["steam_authentication_verified"]
    assert report["files"]["steam_api.dll"]["sha256"]==hashlib.sha256(dll).hexdigest()
    result=reference_compare(root,ref,required,hashlib.sha256(exe).hexdigest())
    assert result["all_match"] and not result["publisher_authenticity_verified"]
    altered=bytearray(dll);altered[-1]=1
    (root/"steam_api.dll").write_bytes(altered)
    result=reference_compare(root,ref,required,hashlib.sha256(exe).hexdigest())
    assert not result["all_match"] and result["files"]["steam_api.dll"]=="different"
    bad=bytearray(dll);struct.pack_into("<H",bad,0x84,0x8664)
    (root/"steam_api.dll").write_bytes(bad)
    assert not dependency_check(root,required)["local_dll_headers_passed"]
print("PASS: missing, wrong architecture, DLL flags, hashes, byte identity and authentication remains unverified")
