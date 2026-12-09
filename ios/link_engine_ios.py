#!/usr/bin/env python3
"""Private, non-executing iPhoneOS engine link diagnostic. No game boot or IPA."""
import argparse
import hashlib
import json
import pathlib
import platform
import re
import subprocess
import sys
import tempfile
from boot_fixture import write_header
from build_runtime_probe import ROOT, RT, H, M, I, SOURCES
from compile_arm64_ios import TARGET, xcrun
from compile_arm64_linux import sha, outside, write_json
from pe_metadata import PE32
from translation_audit import audit, array

FRAMEWORKS=("UIKit","Foundation","Metal","MetalFX","QuartzCore","CoreGraphics",
            "AVFoundation","AudioToolbox","CoreAudio","CoreVideo","CoreMedia",
            "ImageIO","UniformTypeIdentifiers","GameController","CoreHaptics",
            "Vision","VideoToolbox","IOSurface","Security","SystemConfiguration")
CORE_SYMBOLS={"_host_run_guest","_rt_call","_host_find_shim","_rt_has_fn",
              "_rt_fn_count","_rt_fn_addr","_rt_fn_ptr"}
def symbol_set(nm_output):
    return {line.split()[-1] for line in nm_output.splitlines()
            if len(line.split())>=2 and line.split()[-1].startswith("_")}
def expected_symbols(generated):
    table=(generated/"table.c").read_text(encoding="utf-8")
    return {"_"+s for s in array(table,"rt_fn_ptr")}
def evidence_matches(report, archive_digest, source_digest, entry, count):
    return (report.get("target")==TARGET and report.get("compile_complete") is True
            and report.get("archive_verified") is True
            and report.get("archive_sha256")==archive_digest
            and report.get("source_inventory_sha256")==source_digest
            and report.get("entry_address")==entry
            and report.get("native_dispatch_entries")==count)
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--generated",type=pathlib.Path,required=True)
    g=p.add_mutually_exclusive_group(required=True)
    g.add_argument("--exe",type=pathlib.Path)
    g.add_argument("--entry",type=lambda x:int(x,0),help="Independent synthetic fixture only")
    p.add_argument("--authorized-inputs",action="store_true")
    p.add_argument("--archive",type=pathlib.Path,required=True)
    p.add_argument("--compile-report",type=pathlib.Path,required=True)
    p.add_argument("--out",type=pathlib.Path,required=True)
    a=p.parse_args()
    if platform.system()!="Darwin":
        p.error("A private authorized Mac with Xcode is required")
    if a.exe and not a.authorized_inputs:
        p.error("Original inputs require authorization")
    gen,archive,out=a.generated.resolve(),a.archive.resolve(),a.out.resolve()
    protected=[ROOT,gen,archive.parent,a.compile_report.resolve().parent]
    if a.exe: protected.append(a.exe.resolve().parent)
    if a.out.is_symlink() or not all(outside(out,x) for x in protected):
        p.error("Use a separate private output directory outside all input and repository directories")
    out.mkdir(parents=True,exist_ok=True)
    report={"target":TARGET,"mode":"link_diagnostic_only","archive_provenance_verified":False,
            "expected_guest_symbols":0,"linked_guest_symbols":0,"missing_guest_symbols":0,
            "missing_runtime_symbols":[],"entry_symbol_present":False,"native_link_passed":False,
            "host_framework_link_verified":False,"original_game_executed":False,
            "authentication_verified":False,"ios_build_ready":False,"game_build_ready":False}
    try:
        if a.exe:
            pe=PE32(a.exe.read_bytes());entry=pe.base+pe.entry
        else: entry=a.entry
        inv=audit(gen,entry)
        if not inv["static_inventory_passed"]:
            raise ValueError("Generated inventory has static blockers")
        source_digest=hashlib.sha256(json.dumps(inv["source_hashes"],sort_keys=True).encode()).hexdigest()
        archive_digest=sha(archive)
        evidence=json.loads(a.compile_report.read_text(encoding="utf-8"))
        expected=expected_symbols(gen)
        report["expected_guest_symbols"]=len(expected)
        if not evidence_matches(evidence,archive_digest,source_digest,entry,len(expected)):
            raise ValueError("Archive or source inventory does not match compilation report; re-run compiler")
        report["archive_provenance_verified"]=True
        sdk=xcrun("--show-sdk-path")
        cc=xcrun("--find","clang")
        nm=xcrun("--find","nm")
        base=[cc,"-target",TARGET,"-isysroot",sdk]
        # Same in-tree platform host as RuntimeProbe but without the fixture's
        # executable entry point or guest-executing probe functions.
        sources=[s for s in SOURCES if s.name not in ("RuntimeProbe.c","RuntimeProbeApp.m")]
        with tempfile.TemporaryDirectory(prefix="engine-link-",dir=out) as work:
            work=pathlib.Path(work)
            write_header(work/"BootFixture.h")
            objects=[]
            with (out/"link.log").open("wb") as log:
                for i,s in enumerate(sources):
                    obj=work/f"{i}.o"
                    flags=["-O1","-DFNV_GAME_SKYRIM","-DFNV_STRICT_AUDIO_CLOCK","-DFNV_IOS_BOOT_PROBE",
                           *[v for d in (work,RT,H,M,I) for v in ("-I",str(d))]]
                    if s==H/"d3d9_metal.m":
                        flags+=["-DFNV_PROBE","-DFNV_IOS_RUNTIME_PROBE"]
                    flags+=["-fobjc-arc","-Wno-deprecated-declarations"] if s.suffix==".m" else ["-std=gnu11"]
                    subprocess.run(base+flags+["-c",str(s),"-o",str(obj)],stdout=log,stderr=subprocess.STDOUT,check=True)
                    objects.append(str(obj))
                # Strict dyld/framework resolution, force all engine members into
                # the diagnostic dylib. Never load, sign, install or package it.
                linked=work/"engine-link-only.dylib"
                subprocess.run(base+objects+["-dynamiclib","-Wl,-undefined,error","-Xlinker","-force_load","-Xlinker",str(archive),
                               "-install_name","@rpath/engine-link-only.dylib"]+
                               [v for f in FRAMEWORKS for v in ("-framework",f)]+["-lz","-o",str(linked)],
                               stdout=log,stderr=subprocess.STDOUT,check=True)
            symbols=symbol_set(subprocess.check_output([nm,"-gU",str(linked)],text=True))
            missing=expected-symbols
            report.update(linked_guest_symbols=len(expected&symbols),missing_guest_symbols=len(missing),
                          missing_runtime_symbols=sorted(CORE_SYMBOLS-symbols),
                          entry_symbol_present=("_g_"+format(entry,"x")) in symbols)
            subprocess.run(["xcrun","lipo",str(linked),"-verify_arch","arm64"],check=True)
            build=subprocess.check_output(["xcrun","vtool","-show-build",str(linked)],text=True)
            if not re.search(r"^\s*platform\s+IOS\s*$",build,re.M):
                raise ValueError("Linked diagnostic has wrong target platform")
            if missing or report["missing_runtime_symbols"] or not report["entry_symbol_present"]:
                raise ValueError("Linked symbol coverage incomplete")
            if sha(archive)!=archive_digest:
                raise ValueError("Archive changed during linking")
            report.update(host_framework_link_verified=True,native_link_passed=True)
            # Temporary diagnostic dylib is removed; only logs and report remain.
    except (ValueError,OSError,subprocess.SubprocessError) as e:
        report["error"]=str(e)
        print("Link diagnostic failed; inspect private link.log locally.",file=sys.stderr)
    finally:
        write_json(out/"link-report.json",report)
        print(json.dumps(report,indent=2))
    return 0 if report["native_link_passed"] else 1
if __name__=="__main__":
    sys.exit(main())
