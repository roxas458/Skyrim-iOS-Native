#!/usr/bin/env python3
"""Independent authored x86-equivalent P-code tests; no proprietary input."""
import argparse
import json
import pathlib
import subprocess
import sys
from recompile_fixture import EMITTER,fixture,ins,op,const,unique,EAX,ESP,SPACE
from translation_audit import audit

def make_memory():
    # mov eax,[esp+4]; mov ecx,[esp+8]; xor eax,[ecx]; mov [ecx],eax; ret 8
    base=0x401100
    ecx=["register",4,4]
    a,b,c,d=(unique(n) for n in (0x2000,0x2004,0x2008,0x200c))
    return {"entry":base,"name":"fixture_memory","leaf":True,"callees":[],
            "insns":[
                ins(base,4,"MOV EAX,[ESP + 4]",op("INT_ADD",a,ESP,const(4)),op("LOAD",EAX,SPACE,a)),
                ins(base+4,4,"MOV ECX,[ESP + 8]",op("INT_ADD",b,ESP,const(8)),op("LOAD",ecx,SPACE,b)),
                ins(base+8,2,"XOR EAX,[ECX]",op("LOAD",c,SPACE,ecx),op("INT_XOR",EAX,EAX,c)),
                ins(base+10,2,"MOV [ECX],EAX",op("STORE",None,SPACE,ecx,EAX)),
                ins(base+12,3,"RET 0x8",op("LOAD",d,SPACE,ESP),op("INT_ADD",ESP,ESP,const(12)),op("RETURN",None,d))
            ]}

def make_multiply():
    # mov eax,[esp+4]; imul eax,[esp+8]; ret 8 (low 32-bit result)
    base=0x401200
    a,b,c,d=(unique(n) for n in (0x3000,0x3004,0x3008,0x300c))
    return {"entry":base,"name":"fixture_multiply","leaf":True,"callees":[],
            "insns":[
                ins(base,4,"MOV EAX,[ESP + 4]",op("INT_ADD",a,ESP,const(4)),op("LOAD",EAX,SPACE,a)),
                ins(base+4,5,"IMUL EAX,[ESP + 8]",op("INT_ADD",b,ESP,const(8)),op("LOAD",c,SPACE,b),op("INT_MULT",EAX,EAX,c)),
                ins(base+9,3,"RET 0x8",op("LOAD",d,SPACE,ESP),op("INT_ADD",ESP,ESP,const(12)),op("RETURN",None,d))
            ]}

def generate(out):
    out=out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    code=out/"suite.jsonl"
    code.write_text("".join(json.dumps(f)+"\n" for f in (fixture(),make_memory(),make_multiply())),encoding="utf-8")
    generated=out/"generated"
    subprocess.run([sys.executable,"-B",str(EMITTER),str(code),str(generated)],check=True)
    report=audit(generated,0x401000)
    if not report["static_inventory_passed"] or report["native_dispatch_entries"]!=3:
        raise ValueError("Synthetic suite has incomplete translation")
    (out/"inventory.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    print("PASS: three native entry points, no fallback stubs")
    return generated

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out",type=pathlib.Path,required=True)
    generate(p.parse_args().out)
if __name__=="__main__":
    main()
