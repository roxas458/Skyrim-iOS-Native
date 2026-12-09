#!/usr/bin/env python3
"""Private original-engine build preparation. Does not execute or package the game."""
import argparse
import json
import pathlib
import platform
import subprocess
import sys
from compile_arm64_linux import outside, write_json
from engine_validation import read_pe
from recompile_engine import validate_static_input
from translation_audit import audit
from dependency_audit import import_items, source_candidates, summarize
from boot_preflight import data_check

ROOT=pathlib.Path(__file__).resolve().parents[1]

def next_steps(report):
    blockers=[]
    if not report.get("static_checks_passed"):blockers.append("static_input_checks_incomplete")
    if not report.get("apple_sdk_available"):blockers.append("private_apple_sdk_environment_required")
    if not report.get("original_ios_compile_passed"):blockers.append("original_ios_compilation_required")
    if not report.get("original_ios_link_passed"):blockers.append("original_ios_link_required")
    # No existing authorized Steam provider, verified production loader,
    # runtime behavior or device execution evidence can be inferred here.
    blockers.extend(["supported_authentication_not_established",
                     "production_boot_integration_not_verified",
                     "runtime_import_and_resource_behavior_not_verified",
                     "device_execution_not_verified"])
    return blockers

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe",type=pathlib.Path,required=True)
    p.add_argument("--reference",type=pathlib.Path,required=True)
    p.add_argument("--data",type=pathlib.Path,required=True)
    p.add_argument("--generated",type=pathlib.Path,required=True)
    p.add_argument("--expected-sha256",required=True)
    p.add_argument("--authorized-inputs",action="store_true")
    p.add_argument("--out",type=pathlib.Path,required=True)
    p.add_argument("--jobs",type=int,default=2)
    p.add_argument("--optimization",choices=["O0","O1","O2"],default="O1")
    p.add_argument("--check-only",action="store_true",help="Read-only static checks; usable on Windows")
    a=p.parse_args()
    if not a.authorized_inputs:p.error("Original inputs require authorization")
    if not 1<=a.jobs<=16:p.error("--jobs must be 1..16")
    out=a.out.resolve()
    if a.out.is_symlink() or not all(outside(out,x.resolve()) for x in (ROOT,a.exe.parent,a.reference,a.data,a.generated)):
        p.error("Use an independent private output directory")
    out.mkdir(parents=True,exist_ok=True)
    report={"version":"0.8.0","mode":"private_first_boot_preparation",
            "static_checks_passed":False,"apple_sdk_available":False,
            "original_ios_compile_passed":False,"original_ios_link_passed":False,
            "authentication_verified":False,"original_game_executed":False,
            "game_build_ready":False,"ipa_created":False}
    try:
        review=validate_static_input(a.exe,a.reference,a.expected_sha256)
        _,pe=read_pe(a.exe)
        inv=audit(a.generated,pe.base+pe.entry)
        dep=summarize(import_items(pe),source_candidates())
        resources=data_check(a.data)
        report.update(native_dispatch_entries=inv["native_dispatch_entries"],
                      translation_units=inv["translation_units"],skipped_functions=inv["skipped_functions"],
                      static_import_count=dep["total_imports"],unmatched_import_count=len(dep["unmatched_imports"]),
                      base_resource_headers_passed=resources["base_header_checks_passed"],
                      reference_bytes_match=review["reference_comparison"]["all_match"],
                      dynamic_loading_detected=dep["dynamic_loading_detected"])
        report["static_checks_passed"]=bool(inv["static_inventory_passed"] and
            not dep["unmatched_imports"] and resources["base_header_checks_passed"])
        if not report["static_checks_passed"]:raise ValueError("Static input checks incomplete")
        if platform.system()=="Darwin":
            report["apple_sdk_available"]=subprocess.run(["xcrun","--sdk","iphoneos","--show-sdk-path"],
                stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode==0
        if not a.check_only:
            if not report["apple_sdk_available"]:
                raise ValueError("Private Mac with Xcode/iPhoneOS SDK required; Linux objects cannot be used")
            common=["--generated",str(a.generated.resolve()),"--exe",str(a.exe.resolve()),"--authorized-inputs"]
            compile_dir=out/"compile"
            link_dir=out/"link"
            subprocess.run([sys.executable,str(ROOT/"ios/compile_arm64_ios.py"),*common,
                            "--out",str(compile_dir),"--jobs",str(a.jobs),"--optimization",a.optimization],check=True)
            report["original_ios_compile_passed"]=True
            subprocess.run([sys.executable,str(ROOT/"ios/link_engine_ios.py"),*common,
                            "--archive",str(compile_dir/"libskyrim-engine-ios.a"),
                            "--compile-report",str(compile_dir/"compile-report.json"),"--out",str(link_dir)],check=True)
            report["original_ios_link_passed"]=True
    except (ValueError,OSError,subprocess.SubprocessError) as e:
        report["error"]=str(e)
    finally:
        report["blockers"]=next_steps(report)
        write_json(out/"first-boot-report.json",report)
        print(json.dumps(report,indent=2))
    return int("error" in report)
if __name__=="__main__":
    sys.exit(main())
