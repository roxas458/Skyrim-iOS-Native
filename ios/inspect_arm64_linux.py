#!/usr/bin/env python3
"""Read-only ARM64 Linux object symbol census, no original code execution."""
import argparse
import json
import pathlib
import subprocess
import sys
from compile_arm64_linux import elf_arm64
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--object",type=pathlib.Path,required=True)
    a=p.parse_args()
    if not elf_arm64(a.object):
        p.error("Expected an ARM64 relocatable ELF object")
    def names(*flags):
        return {line.split()[0] for line in subprocess.check_output(["aarch64-linux-gnu-nm","-P",*flags,str(a.object)],text=True).splitlines() if len(line.split())>=2}
    defs=names("--defined-only")
    refs=names("--undefined-only")
    result={"target":"aarch64-linux-gnu","defined_guest_symbols":sum(s.startswith("g_") for s in defs),
            "dispatch_table_present":all(s in defs for s in ("rt_fn_addr","rt_fn_ptr","rt_fn_count")),
            "undefined_native_symbol_count":len(refs),
            "undefined_native_symbols":sorted(refs),
            "undefined_guest_symbol_count":sum(s.startswith("g_") for s in refs),
            "undefined_runtime_symbol_count":sum(s.startswith(("rt_","host_")) for s in refs),
            "ios_link_verified":False,"authentication_verified":False,"game_build_ready":False}
    print(json.dumps(result,indent=2))
    return int(not result["dispatch_table_present"] or result["undefined_guest_symbol_count"]!=0)
if __name__=="__main__":
    sys.exit(main())
