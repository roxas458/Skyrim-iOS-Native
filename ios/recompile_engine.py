#!/usr/bin/env python3
"""Private read-only TESV.exe review and opt-in Ghidra/MacBeth source generation.

No executable modification, decryption, protection removal, authentication
substitution, code upload or playable build. Windows supports review;
generation requires an installed, trusted POSIX Ghidra host.
"""
import argparse
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import sys

ROOT=pathlib.Path(__file__).resolve().parents[1]
SCRIPTS=ROOT/"tools/ghidra"
EMITTER=ROOT/"tools/translate/emit.py"
MAX_FILE=128*1024*1024

def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()

def inspect(path):
    if path.name.casefold()!="tesv.exe" or not path.is_file() or path.is_symlink():
        raise ValueError("Select the original local TESV.exe file")
    if not 1024<=path.stat().st_size<=MAX_FILE:
        raise ValueError("Unexpected executable size")
    data=path.read_bytes()
    def u16(o): return struct.unpack_from("<H",data,o)[0]
    def u32(o): return struct.unpack_from("<I",data,o)[0]
    if data[:2]!=b"MZ": raise ValueError("Not a PE executable")
    pe=u32(0x3c)
    if pe<64 or pe+24>len(data) or data[pe:pe+4]!=b"PE\0\0":
        raise ValueError("Invalid PE header")
    machine,count,optsz=u16(pe+4),u16(pe+6),u16(pe+20)
    opt=pe+24
    if machine!=0x14c or optsz<96 or not 1<=count<=96 or u16(opt)!=0x10b:
        raise ValueError("Expected 32-bit x86 PE")
    if opt+optsz+count*40>len(data):
        raise ValueError("Truncated section table")
    ep,base=u32(opt+16),u32(opt+28)
    entry_section=None
    suspicious=[]
    for i in range(count):
        o=opt+optsz+i*40
        name=data[o:o+8].split(b"\0",1)[0].decode("ascii","replace")
        vs,va,rs,rp=struct.unpack_from("<4I",data,o+8)
        if rs and (rp>len(data) or rs>len(data)-rp):
            raise ValueError("Invalid section file bounds")
        if va<=ep<va+max(vs,rs):
            entry_section=name
        if name.casefold().startswith((".bind",".vmp",".themida","upx",".upx",".packed")):
            suspicious.append(name)
    reasons=[]
    if entry_section!=".text": reasons.append("entry_not_in_normal_text")
    if suspicious: reasons.append("known_protection_or_packer_section")
    if base!=0x400000: reasons.append("unsupported_image_base")
    return {"schema":1,"sha256":hashlib.sha256(data).hexdigest(),
            "bytes":len(data),"format":"PE32-x86","entry_section":entry_section,
            "known_protection_indicators":suspicious,"blockers":reasons,
            "analysis_candidate":not reasons,"exact_build_verified":False,
            "authentication_verified":False,"generation_approved":False,
            "game_build_ready":False}

def generate(exe,out,headless,expected):
    report=inspect(exe)
    if report["blockers"]:
        raise ValueError("Input blocked: "+", ".join(report["blockers"]))
    if not re.fullmatch(r"[a-fA-F0-9]{64}",expected) or expected.lower()!=report["sha256"]:
        raise ValueError("Input hash does not match independently reviewed executable")
    if sys.platform=="win32":
        raise ValueError("Use a trusted macOS/Linux/WSL Ghidra host for generation")
    out=out.resolve()
    exe=exe.resolve()
    for path in (ROOT,exe.parent):
        if out==path or out in path.parents or path in out.parents:
            raise ValueError("Output must be outside repository and game directory")
    if not headless.is_file():
        raise ValueError("Select installed Ghidra analyzeHeadless")
    out.mkdir(parents=True,exist_ok=False)
    project=out/"ghidra"
    project.mkdir()
    pcode=out/"all.jsonl"
    # Operate only on a fresh analysis project, never patch the original EXE.
    # Generic export, no per-build proprietary symbol import or protection removal.
    with (out/"ghidra.log").open("x",encoding="utf-8") as log:
        subprocess.run([str(headless.resolve()),str(project),"skyrim",
            "-import",str(exe),"-scriptPath",str(SCRIPTS),
            "-postScript","FixNoReturn.java",
            "-postScript","ResolveJumpTables.java",
            "-postScript","FixEntries.java",str(out),
            "-postScript","DumpPcode.java",str(pcode),"all"],
            stdout=log,stderr=subprocess.STDOUT,check=True)
    if not pcode.is_file() or pcode.stat().st_size==0:
        raise ValueError("Ghidra produced no P-code")
    generated=out/"generated"
    cmd=[sys.executable,"-B",str(EMITTER),str(pcode),str(generated)]
    extra=out/"extra_entries.json"
    if extra.is_file(): cmd+=["--extra",str(extra)]
    with (out/"emitter.log").open("x",encoding="utf-8") as log:
        subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True)
    coverage=json.loads((generated/"emit_report.json").read_text())
    if not isinstance(coverage["emitted"],int) or coverage["emitted"]<=0:
        raise ValueError("No native functions emitted")
    if sha(exe)!=report["sha256"]:
        raise ValueError("Executable changed during analysis")
    report.update({"generation_complete":True,"emitted_entries":coverage["emitted"],
                   "skipped_functions":coverage["skipped"],"emitter_sha256":sha(EMITTER),
                   "flaglive_sha256":sha(EMITTER.with_name("flaglive.py")),
                   "exact_build_verified":False,"game_build_ready":False})
    (out/"local-result.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="action",required=True)
    review=sub.add_parser("review")
    review.add_argument("--exe",required=True,type=pathlib.Path)
    gen=sub.add_parser("generate")
    for name in ("exe","out","headless"):
        gen.add_argument("--"+name,required=True,type=pathlib.Path)
    gen.add_argument("--expected-sha256",required=True)
    gen.add_argument("--authorized-inputs",required=True,action="store_true")
    a=p.parse_args()
    try:
        report=(inspect(a.exe) if a.action=="review" else
                generate(a.exe,a.out,a.headless,a.expected_sha256))
        print(json.dumps(report,indent=2))
        return 0 if not report["blockers"] else 1
    except (OSError,ValueError,struct.error,subprocess.SubprocessError) as e:
        print(f"Engine review/generation failed: {e}",file=sys.stderr)
        return 2
if __name__=="__main__":
    raise SystemExit(main())
