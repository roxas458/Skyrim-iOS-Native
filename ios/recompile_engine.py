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
from pe_metadata import PE32, EXPECTED_FIXED_VERSION, EXPECTED_VERSION
from translation_audit import audit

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
    if not 1024<=len(data)<=MAX_FILE:
        raise ValueError("Executable size changed during review")
    pe=PE32(data)
    ep,base=pe.entry,pe.base
    entry_section=None
    executable=False
    suspicious=[]
    for name,va,extent,rp,rs,flags in pe.sections:
        if va<=ep<va+extent:
            entry_section=name
            executable=bool(flags&0x20000000) and ep-va<rs
        if name.casefold().startswith((".bind",".vmp",".themida","upx",".upx",".packed")):
            suspicious.append(name)
    reasons=[]
    if entry_section!=".text": reasons.append("entry_not_in_normal_text")
    if not executable: reasons.append("entry_not_in_file_backed_executable_section")
    if suspicious: reasons.append("known_protection_or_packer_section")
    if base!=0x400000: reasons.append("unsupported_image_base")
    metadata_errors=[]
    try: version=pe.version()
    except (ValueError,struct.error) as e:
        version=None
        metadata_errors.append("version: "+str(e))
        reasons.append("malformed_version_metadata")
    try: dlls=pe.imports()
    except (ValueError,struct.error,UnicodeError) as e:
        dlls=[]
        metadata_errors.append("imports: "+str(e))
        reasons.append("malformed_import_metadata")
    # Four numeric components are only a coarse version-family check.
    # This cannot prove the fifth textual build component or exact identity.
    version_match=bool(version and version["file"]==EXPECTED_FIXED_VERSION)
    if version is None:
        reasons.append("file_version_unverified")
    elif not version_match:
        reasons.append("unexpected_file_version")
    auth_imports=[dll for dll in dlls if dll.startswith(("steam_api","steamclient"))]
    if auth_imports:
        reasons.append("ordinary_steam_authentication_not_validated_on_ios")
    return {"schema":2,"sha256":hashlib.sha256(data).hexdigest(),
            "bytes":len(data),"format":"PE32-x86","entry_section":entry_section,
            "known_protection_indicators":suspicious,
            "expected_macbeth_version":EXPECTED_VERSION,
            "fixed_file_version":version["file"] if version else None,
            "fixed_product_version":version["product"] if version else None,
            "version_family_matches":version_match,
            "static_import_dlls":dlls,
            "steam_imports_detected":bool(auth_imports),
            "metadata_errors":metadata_errors,"blockers":reasons,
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
    pe=PE32(exe.read_bytes())
    inventory=audit(generated,pe.base+pe.entry)
    report.update({"translation_inventory":inventory,"generation_complete":True,"emitted_entries":coverage["emitted"],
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
