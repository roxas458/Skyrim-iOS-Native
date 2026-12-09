#!/usr/bin/env python3
"""Read-only import and local dependency audit; no original code execution."""
import argparse
import collections
import json
import pathlib
import re
import struct
import sys
from boot_preflight import data_check
from engine_validation import read_pe, dependency_check

ROOT=pathlib.Path(__file__).resolve().parents[1]
HOST=ROOT/"upstream/recomp/host"
TABLES={
 "shims_kernel32.c":("kernel32",), "shims_sync.c":("sync_shims",),
 "shims_files.c":("file_shims",), "shims_text.c":("text_shims",),
 "shims_win.c":("win_shims",), "shims_wsock.c":("wsock_shims",),
 "dinput.c":("dinput_shims","xinput_shims"), "dsound.c":("dsound_shims",),
 "d3d9.c":("d3d9_shims",), "d3dx9.c":("d3dx_shims",),
 "media.c":("media_shims",), "mmio.c":("mmio_shims",), "xaudio2.c":("xaudio_shims",)
}
def import_items(pe):
    """Inventory regular and delay-load imports; bound descriptors and thunks."""
    result=set()
    total=0
    for directory,width,kind in ((1,20,"static"),(13,32,"delay")):
        rva,size=pe.directory(directory)
        if not rva and not size: continue
        if not rva or not width<=size<=1024*1024:
            raise ValueError("Invalid "+kind+" import directory")
        for i in range(min(size//width,4096)):
            o=pe.mapped(rva+i*width,width)
            fields=struct.unpack_from("<"+"I"*(width//4),pe.data,o)
            if not any(fields): break
            if directory==1:
                lookup,_,_,name,iat=fields
                lookup=lookup or iat
                convert=lambda x:x
            else:
                attrs,name,_,iat,lookup,_,_,_=fields
                if attrs not in (0,1): raise ValueError("Unknown delay import attributes")
                convert=lambda x: x if attrs&1 else x-pe.base
                lookup=lookup or iat
            if not name or not lookup: raise ValueError("Missing import name or lookup table")
            dll=pe.string(convert(name)).casefold()
            for k in range(65536):
                val=pe.u32(pe.mapped(convert(lookup)+k*4,4))
                if not val: break
                total+=1
                if total>200000: raise ValueError("Too many import entries")
                if val&0x80000000:
                    if val&0x7fff0000: raise ValueError("Invalid ordinal import")
                    symbol="#"+str(val&0xffff)
                else:
                    symbol=pe.string(convert(val)+2)
                result.add((kind,dll,symbol))
            else: raise ValueError("Unterminated import lookup table")
        else: raise ValueError("Unterminated "+kind+" descriptors")
    return sorted(result)
def source_candidates(host=HOST):
    """Conservative textual census of registered names, not compiled capability."""
    names=set()
    for file,tables in TABLES.items():
        src=(host/file).read_text(encoding="utf-8")
        src=re.sub(r"/\*.*?\*/|//[^\n]*","",src,flags=re.S)
        for table in tables:
            if table=="kernel32":
                m=re.search(r"static\s+const\s+Shim\s+kernel32\[\]\s*=\s*\{(.*?)\};",src,re.S)
            else:
                m=re.search(r"\bSHIM_TABLE\(\s*"+table+r"\s*,",src)
                # Macro tables end with double close parens or a literal-entry close.
                # Explicit table initializer is easier to delimit by its semicolon.
                explicit=re.search(r"\bconst\s+ShimTable\s+"+table+r"\s*=\s*\{(.*?)\};",src,re.S)
                if explicit: m=explicit
                elif m:
                    # The initial regex may consume a partial entry at a newline;
                    # use balanced parentheses for the complete macro invocation.
                    start=src.find("(",m.start())
                    depth=0
                    for pos in range(start,len(src)):
                        if src[pos]=="(":depth+=1
                        elif src[pos]==")":
                            depth-=1
                            if not depth:break
                    if depth:raise ValueError("Unbalanced shim registration: "+table)
                    body=src[start+1:pos]
                    names.update(re.findall(r"\b[ES]\(\s*([A-Za-z_]\w*)\s*\)",body))
                    names.update(re.findall(r'\{\s*"([^"]+)"\s*,',body))
                    if table=="wsock_shims":
                        names.update("wsock32#"+n for n in re.findall(r"\bO\(\s*(\d+)\s*,",body))
                    continue
            if not m: raise ValueError("Missing source registration: "+table)
            body=m.group(1)
            names.update(re.findall(r"\b[ES]\(\s*([A-Za-z_]\w*)\s*\)",body))
            names.update(re.findall(r'\{\s*"([^"]+)"\s*,',body))
    return names
def classify(dll,name,candidates):
    if dll.startswith("steam_api"):
        return "authentication_requires_supported_provider"
    key=dll.split(".",1)[0]+name if name.startswith("#") else name
    if key in candidates: return "source_registration_candidate"
    return "not_found_in_scanned_tables"
def summarize(items,candidates):
    by=collections.defaultdict(lambda:collections.Counter())
    missing=[]
    dynamic=False
    for kind,dll,name in items:
        state=classify(dll,name,candidates)
        by[dll][state]+=1
        by[dll][kind+"_imports"]+=1
        if state=="not_found_in_scanned_tables":
            missing.append({"dll":dll,"symbol":name,"kind":kind})
        if name in ("GetProcAddress","LoadLibraryA","LoadLibraryW","LoadLibraryExA","LoadLibraryExW"):
            dynamic=True
    return {"total_imports":len(items),"libraries":dict(sorted((dll,dict(counts)) for dll,counts in by.items())),
            "unmatched_imports":missing,"dynamic_loading_detected":dynamic,
            "source_candidates_are_not_verified_implementations":True,
            "dynamic_import_coverage_verified":False,
            "native_dll_execution_verified":False,"authentication_verified":False,
            "game_build_ready":False}
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe",required=True,type=pathlib.Path)
    p.add_argument("--data",required=True,type=pathlib.Path)
    a=p.parse_args()
    try:
        _,pe=read_pe(a.exe)
        items=import_items(pe)
        report=summarize(items,source_candidates())
        deps=dependency_check(a.exe.parent,sorted({dll for _,dll,_ in items}))
        report["local_dll_headers"]={name:info["state"] for name,info in deps["files"].items()}
        report["resources"]=data_check(a.data)
        report["original_game_executed"]=False
        report["audit_complete"]=True
        print(json.dumps(report,indent=2))
    except (ValueError,OSError,struct.error) as e:
        print(json.dumps({"error":str(e),"audit_complete":False,"game_build_ready":False}))
        return 2
    return 0
if __name__=="__main__":
    sys.exit(main())
