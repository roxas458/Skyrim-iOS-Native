#!/usr/bin/env python3
"""Exercise the inherited emitter on synthetic x86-equivalent P-code."""
import argparse
import json
import pathlib
import subprocess
import sys

ROOT=pathlib.Path(__file__).resolve().parents[1]
EMITTER=ROOT/"tools/translate/emit.py"
BASE=0x401000
EAX=["register",0,4]
ESP=["register",16,4]
ECX=["register",4,4]
SPACE=["const",0,8]
def const(n): return ["const",n,4]
def unique(n): return ["unique",n,4]
def op(name,out,*args): return [name,out,list(args)]
def ins(a,length,m,*ops):
    return {"a":a,"len":length,"m":m,"ops":list(ops)}

def fixture():
    # Corresponds to independent machine instructions:
    # mov eax,[esp+4]; add eax,[esp+8]; ret 8.
    # No game-derived data. P-code is authored, not exported by Ghidra.
    a,b,c,d,e=(unique(n) for n in (0x1000,0x1004,0x1008,0x100c,0x1010))
    return {"entry":BASE,"name":"fixture_add","leaf":True,"callees":[],
            "insns":[
                ins(BASE,4,"MOV EAX,[ESP + 4]",
                    op("INT_ADD",a,ESP,const(4)),op("LOAD",EAX,SPACE,a)),
                ins(BASE+4,4,"ADD EAX,[ESP + 8]",
                    op("INT_ADD",b,ESP,const(8)),op("LOAD",c,SPACE,b),
                    op("INT_ADD",EAX,EAX,c)),
                ins(BASE+8,3,"RET 0x8",
                    op("LOAD",d,SPACE,ESP),op("INT_ADD",ESP,ESP,const(12)),
                    op("RETURN",None,d))
            ]}

def generate(out):
    out=out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    pcode=out/"fixture.jsonl"
    pcode.write_text(json.dumps(fixture())+"\n",encoding="utf-8")
    generated=out/"generated"
    subprocess.run([sys.executable,"-B",str(EMITTER),str(pcode),str(generated)],check=True)
    report=json.loads((generated/"emit_report.json").read_text())
    if report["emitted"]!=1 or report["skipped"]!=0:
        raise ValueError(f"Unexpected fixture coverage: {report}")
    if not (generated/"table.c").is_file() or not list(generated.glob("tu_*.c")):
        raise ValueError("Emitter did not produce source and dispatch table")
    return generated

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out",required=True,type=pathlib.Path)
    print(generate(p.parse_args().out))
