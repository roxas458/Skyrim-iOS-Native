#!/usr/bin/env python3
"""Read-only local preflight. Never executes, alters or uploads a game file."""
import argparse
import json
import pathlib
import stat
import struct
from recompile_engine import inspect

# Presence/header checks only, not a content integrity or ownership verifier.
BASE=("skyrim.esm","update.esm","skyrim - meshes.bsa","skyrim - textures.bsa",
      "skyrim - interface.bsa","skyrim - sounds.bsa")
DLC=("dawnguard.esm","hearthfires.esm","dragonborn.esm")

def data_check(folder):
    missing=[];invalid=[];duplicates=[]
    found={}
    if folder.is_symlink() or not folder.is_dir():
        return {"present":False,"missing":list(BASE),"invalid":[],"duplicates":[],
                "dlc_masters":[],"base_header_checks_passed":False}
    for path in folder.iterdir():
        name=path.name.casefold()
        if name not in BASE+DLC: continue
        if name in found:
            duplicates.append(name);continue
        found[name]=path
    ok=[]
    for name in BASE+DLC:
        path=found.get(name)
        if path is None:
            if name in BASE:missing.append(name)
            continue
        try:
            if not stat.S_ISREG(path.lstat().st_mode):raise ValueError("not a regular file")
            with path.open("rb") as f:header=f.read(12)
            if name.endswith(".esm"):
                valid=len(header)==12 and header[:4]==b"TES4"
            else:
                valid=len(header)==12 and header[:4]==b"BSA\0" and struct.unpack_from("<I",header,4)[0]==104
            if not valid:raise ValueError("wrong header")
            ok.append(name)
        except (OSError,ValueError,struct.error):invalid.append(name)
    return {"present":True,"missing":missing,"invalid":invalid,"duplicates":sorted(set(duplicates)),
            "dlc_masters":[n for n in DLC if n in ok],
            "base_header_checks_passed":all(n in ok for n in BASE) and not duplicates}

def preflight(exe,data):
    pe=inspect(exe)
    assets=data_check(data)
    blockers=list(pe["blockers"])
    if not assets["base_header_checks_passed"]:blockers.append("base_resource_header_checks_incomplete")
    # These require independent evidence; static metadata cannot establish them.
    blockers.extend(["exact_original_build_identity_not_verified","authorized_ios_authentication_not_verified",
                     "original_game_native_link_not_verified"])
    return {"schema":1,"executable":pe,"resources":assets,
            "blockers":blockers,"original_game_boot_ready":False,
            "original_game_executed":False}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe",required=True,type=pathlib.Path)
    p.add_argument("--data",required=True,type=pathlib.Path)
    args=p.parse_args()
    try: result=preflight(args.exe,args.data)
    except (OSError,ValueError,struct.error) as e:
        print(json.dumps({"schema":1,"error":str(e),"original_game_boot_ready":False}))
        return 2
    print(json.dumps(result,indent=2))
    return 1
if __name__=="__main__":
    raise SystemExit(main())
