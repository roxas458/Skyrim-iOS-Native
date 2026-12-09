#!/usr/bin/env python3
"""Synthetic header checks and boot fixture invariants."""
import pathlib
import struct
import tempfile
from boot_fixture import image
from boot_preflight import BASE,data_check
from pe_metadata import PE32

b=image()
p=PE32(b)
assert p.imports()==["kernel32.dll"]
assert struct.unpack_from("<I",b,p.mapped(0x1100,4))[0]==0x534b5952
assert struct.unpack_from("<I",b,p.mapped(0x2050,4))[0]==0x2080
with tempfile.TemporaryDirectory() as work:
    data=pathlib.Path(work)/"Data"
    assert not data_check(data)["base_header_checks_passed"]
    data.mkdir()
    for name in BASE:
        header=b"TES4"+b"\0"*8 if name.endswith(".esm") else b"BSA\0"+struct.pack("<II",104,36)
        (data/name).write_bytes(header)
    assert data_check(data)["base_header_checks_passed"]
    (data/"skyrim - textures.bsa").write_bytes(b"BSA\0"+struct.pack("<II",105,36))
    assert "skyrim - textures.bsa" in data_check(data)["invalid"]
    (data/"update.esm").unlink()
    assert "update.esm" in data_check(data)["missing"]
print("PASS: synthetic PE mapping layout and resource header preflight")
