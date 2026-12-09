#!/usr/bin/env python3
"""Verify the emitter's generated dispatch inventory without running guest code."""
import argparse
import hashlib
import json
import pathlib
import re
import stat

def file_digest(path):
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError("Expected regular generated file")
    with path.open("rb") as f:
        h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b""):h.update(block)
        return h.hexdigest()

def array(text,name):
    matches=re.findall(r"\b"+name+r"\s*\[\s*\]\s*=\s*\{([^}]*)\}\s*;",text)
    if len(matches)!=1:raise ValueError("Expected one dispatch array: "+name)
    return [v.strip() for v in matches[0].split(",") if v.strip()]

def audit(folder,entry):
    if folder.is_symlink() or not folder.is_dir():raise ValueError("Expected generated directory")
    sources=[folder/"table.c",folder/"stubs.c",*sorted(folder.glob("tu_*.c"))]
    if len(sources)<3:raise ValueError("Missing translation units")
    hashes={p.name:file_digest(p) for p in sources}
    table=sources[0].read_text(encoding="utf-8")
    addresses=array(table,"rt_fn_addr")
    symbols=array(table,"rt_fn_ptr")
    if any(not re.fullmatch(r"0x[0-9a-fA-F]{1,8}u",v) for v in addresses):
        raise ValueError("Invalid address in dispatch inventory")
    addresses=[int(v[:-1],16) for v in addresses]
    counts=re.findall(r"\bconst\s+int\s+rt_fn_count\s*=\s*(\d+)\s*;",table)
    if len(counts)!=1 or int(counts[0])!=len(addresses) or len(symbols)!=len(addresses):
        raise ValueError("Dispatch table count mismatch")
    if not addresses or addresses!=sorted(set(addresses)):
        raise ValueError("Empty, duplicate or unsorted dispatch addresses")
    if any(not re.fullmatch(r"g_[0-9a-fA-F]+",s) or int(s[2:],16)!=a
           for a,s in zip(addresses,symbols)):
        raise ValueError("Dispatch symbol/address mismatch")
    report_file=folder/"emit_report.json"
    hashes[report_file.name]=file_digest(report_file)
    report=json.loads(report_file.read_text(encoding="utf-8"))
    skipped=report.get("skipped")
    if type(skipped)!=int or skipped<0 or report.get("emitted")!=len(addresses):
        raise ValueError("Emitter report mismatch")
    stubs=sources[1].read_text(encoding="utf-8")
    fallback=re.findall(r"\bvoid\s+g_([0-9a-fA-F]+)\s*\(CPU\s*\*\s*c\s*\)\s*\{\s*rt_fallback\s*\(",stubs)
    fallback_addresses={int(s,16) for s in fallback}
    if set(addresses)&fallback_addresses:raise ValueError("Fallback entry in native table")
    blockers=[]
    if entry not in addresses:blockers.append("entry_not_emitted")
    if skipped:blockers.append("skipped_functions")
    if fallback_addresses:blockers.append("interpreter_fallback_required")
    return {"schema":1,"native_dispatch_entries":len(addresses),
            "translation_units":len(sources)-2,"skipped_functions":skipped,
            "fallback_stubs":len(fallback_addresses),"entry_present":entry in addresses,
            "source_hashes":hashes,"static_blockers":blockers,
            "static_inventory_passed":not blockers,"behavior_verified":False,
            "authentication_verified":False,"game_build_ready":False}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--generated",type=pathlib.Path,required=True)
    p.add_argument("--entry",type=lambda x:int(x,0),required=True)
    a=p.parse_args()
    try: result=audit(a.generated,a.entry)
    except (OSError,ValueError) as e:
        print(json.dumps({"error":str(e),"game_build_ready":False}))
        return 2
    print(json.dumps(result,indent=2))
    return int(bool(result["static_blockers"]))
if __name__=="__main__":
    raise SystemExit(main())
