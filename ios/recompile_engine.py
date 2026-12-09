#!/usr/bin/env python3
"""Private read-only TESV.exe review and opt-in Ghidra/MacBeth source generation.

No executable modification, decryption, protection removal, authentication
substitution, code upload or playable build. Windows and POSIX support
private static translation using an installed, trusted Ghidra host.
Static translation is separate from authentication and playable linking.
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
from engine_validation import reference_compare, dependency_check

ROOT=pathlib.Path(__file__).resolve().parents[1]
SCRIPTS=ROOT/"tools/ghidra"
EMITTER=ROOT/"tools/translate/emit.py"
MAX_FILE=128*1024*1024
AUTH_BLOCKER="ordinary_steam_authentication_not_validated_on_ios"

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
        reasons.append(AUTH_BLOCKER)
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
            "analysis_candidate":not reasons,
            "static_translation_candidate":not [reason for reason in reasons if reason!=AUTH_BLOCKER],
            "exact_build_verified":False,
            "authentication_verified":False,"generation_approved":False,
            "game_build_ready":False}

def validate_static_input(exe,reference,expected):
    report=inspect(exe)
    # Authentication is still a launch blocker. It does not prevent static
    # translation of a verified, authorized unmodified input. No packed image
    # is accepted and no authentication code or import is replaced.
    static_blockers=[reason for reason in report["blockers"] if reason!=AUTH_BLOCKER]
    if static_blockers:
        raise ValueError("Static translation blocked: "+", ".join(static_blockers))
    if not re.fullmatch(r"[a-fA-F0-9]{64}",expected) or expected.lower()!=report["sha256"]:
        raise ValueError("Input hash does not match reviewed executable")
    dependencies=dependency_check(exe.parent,report["static_import_dlls"])
    if not dependencies["local_dll_headers_passed"]:
        raise ValueError("Required local DLL headers not validated")
    identity=reference_compare(exe.parent,reference,dependencies["required_local_dlls"],report["sha256"])
    if not identity["all_match"]:
        raise ValueError("Files differ from separate verified original installation: "+json.dumps(identity["files"]))
    report["reference_comparison"]=identity
    report["static_translation_only"]=True
    return report

def headless_command(headless,args,windows=None):
    if windows is None: windows=sys.platform=="win32"
    headless=headless.resolve()
    if not windows:return [str(headless),*args]
    if headless.name.casefold()!="analyzeheadless.bat":
        raise ValueError("Select Ghidra support/analyzeHeadless.bat on Windows")
    parts=[str(headless),*map(str,args)]
    # cmd.exe expands special characters even inside quoted batch arguments.
    # Reject these rather than interpolating arbitrary shell text.
    if any(any(c in value for c in '%!&|<>^"\r\n') for value in parts):
        raise ValueError("Unsupported shell metacharacter in Ghidra path")
    import os
    comspec=os.environ.get("COMSPEC",r"C:\Windows\System32\cmd.exe")
    if any(c in comspec for c in '%!&|<>^"\r\n'):
        raise ValueError("Invalid cmd.exe path")
    return '"'+comspec+'" /d /v:off /s /c "'+" ".join('"'+value+'"' for value in parts)+'"'

def generate(exe,out,headless,expected,reference):
    report=validate_static_input(exe,reference,expected)
    out=out.resolve()
    exe=exe.resolve()
    for path in (ROOT,exe.parent,reference.resolve()):
        if out==path or out in path.parents or path in out.parents:
            raise ValueError("Output must be outside repository and game directory")
    if not headless.is_file() or headless.is_symlink():
        raise ValueError("Select installed Ghidra analyzeHeadless")
    if sys.platform=="win32" and headless.name.casefold()!="analyzeheadless.bat":
        raise ValueError("Select Ghidra support/analyzeHeadless.bat")
    out.mkdir(parents=True,exist_ok=False)
    project=out/"ghidra"
    project.mkdir()
    pcode=out/"all.jsonl"
    # Operate only on a fresh analysis project, never patch the original EXE.
    # Generic export, no per-build proprietary symbol import or protection removal.
    with (out/"ghidra.log").open("x",encoding="utf-8") as log:
        args=[str(project),"skyrim","-import",str(exe),"-scriptPath",str(SCRIPTS),
              "-postScript","FixNoReturn.java","-postScript","ResolveJumpTables.java",
              "-postScript","FixEntries.java",str(out),
              "-postScript","DumpPcode.java",str(pcode),"all"]
        print("Analyzing original input with Ghidra; progress in "+str(out/"ghidra.log"),file=sys.stderr,flush=True)
        subprocess.run(headless_command(headless,args),stdout=log,stderr=subprocess.STDOUT,check=True)
    if not pcode.is_file() or pcode.stat().st_size==0:
        raise ValueError("Ghidra produced no P-code")
    generated=out/"generated"
    cmd=[sys.executable,"-B",str(EMITTER),str(pcode),str(generated)]
    extra=out/"extra_entries.json"
    if extra.is_file(): cmd+=["--extra",str(extra)]
    print("Translating private P-code to C; progress in "+str(out/"emitter.log"),file=sys.stderr,flush=True)
    with (out/"emitter.log").open("x",encoding="utf-8") as log:
        subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True)
    coverage=json.loads((generated/"emit_report.json").read_text())
    if not isinstance(coverage["emitted"],int) or coverage["emitted"]<=0:
        raise ValueError("No native functions emitted")
    if sha(exe)!=report["sha256"]:
        raise ValueError("Executable changed during analysis")
    pe=PE32(exe.read_bytes())
    inventory=audit(generated,pe.base+pe.entry)
    report.update({"translation_inventory":inventory,"generation_complete":True,
                   "original_game_executed":False,"authentication_verified":False,"emitted_entries":coverage["emitted"],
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
    for name in ("exe","out","headless","reference"):
        gen.add_argument("--"+name,required=True,type=pathlib.Path)
    gen.add_argument("--expected-sha256",required=True)
    gen.add_argument("--authorized-inputs",required=True,action="store_true")
    a=p.parse_args()
    try:
        report=(inspect(a.exe) if a.action=="review" else
                generate(a.exe,a.out,a.headless,a.expected_sha256,a.reference))
        print(json.dumps(report,indent=2))
        return (0 if report.get("generation_complete") else (0 if not report["blockers"] else 1))
    except (OSError,ValueError,struct.error,subprocess.SubprocessError) as e:
        print(f"Engine review/generation failed: {e}",file=sys.stderr)
        return 2
if __name__=="__main__":
    raise SystemExit(main())
