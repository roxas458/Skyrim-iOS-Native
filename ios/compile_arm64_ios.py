#!/usr/bin/env python3
"""Compile private generated C to an iPhoneOS ARM64 static archive; never execute it."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import platform
import struct
import subprocess
import sys
import time

from compile_arm64_linux import sha, outside, write_json
from pe_metadata import PE32
from translation_audit import audit

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = ROOT / "upstream/recomp/rt.h"
TARGET = "arm64-apple-ios18.0"
MIN_OS = 18 << 16

def macho_ios_object(path):
    """Require a thin ARM64 MH_OBJECT with an iOS device build-version command."""
    try:
        with path.open("rb") as f:
            h = f.read(32)
            if len(h) != 32:
                return False
            magic, cpu, subtype, kind, ncmds, size, flags, reserved = struct.unpack("<8I", h)
            if (magic, cpu, kind) != (0xfeedfacf, 0x0100000c, 1):
                return False
            if subtype & 0xffffff != 0 or not 0 < ncmds <= 4096 or size > 16*1024*1024:
                return False
            data = f.read(size)
            if len(data) != size:
                return False
        pos, builds = 0, []
        for _ in range(ncmds):
            if pos+8 > size:
                return False
            cmd, count = struct.unpack_from("<II", data, pos)
            if count < 8 or count % 8 or pos+count > size:
                return False
            if cmd == 0x32:
                if count < 24:
                    return False
                plat, minos, sdk, ntools = struct.unpack_from("<4I", data, pos+8)
                if count != 24+ntools*8:
                    return False
                builds.append((plat,minos))
            pos += count
        return pos == size and builds == [(2, MIN_OS)]
    except OSError:
        return False

def xcrun(*args):
    return subprocess.check_output(["xcrun","--sdk","iphoneos",*args],text=True).strip()

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--generated", required=True, type=pathlib.Path)
    group = p.add_mutually_exclusive_group(required=True)
    group.add_argument("--exe", type=pathlib.Path, help="Local authorized original PE; read only for entry address")
    group.add_argument("--entry", type=lambda x:int(x,0), help="Independent synthetic fixture entry")
    p.add_argument("--authorized-inputs", action="store_true")
    p.add_argument("--out", required=True, type=pathlib.Path)
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--optimization", choices=["O0","O1","O2"], default="O1")
    a = p.parse_args()
    if platform.system() != "Darwin":
        p.error("Use a private authorized Mac with Xcode and the iPhoneOS SDK; Linux ELF cannot be reused")
    if a.exe and not a.authorized_inputs:
        p.error("Original inputs must be authorized; use --authorized-inputs only for your lawful local copy")
    if not 1 <= a.jobs <= 16:
        p.error("--jobs must be 1..16")
    if a.generated.is_symlink() or a.out.is_symlink():
        p.error("Symlinked input/output directory is not supported")
    src, out = a.generated.resolve(), a.out.resolve()
    if not all(outside(out,x) for x in (ROOT,src)) or (a.exe and not outside(out,a.exe.resolve().parent)):
        p.error("Output must be outside repository, input and game directories")
    out.mkdir(parents=True,exist_ok=True)
    start = time.monotonic()
    report = {"target":TARGET,"platform":"iphoneos","compile_only":True,
              "native_dispatch_entries":0,"translation_units":0,
              "compiled_objects":0,"cached_objects":0,"failed_objects":[],
              "archive_verified":False,"compile_complete":False,
              "original_game_executed":False,"authentication_verified":False,
              "ios_build_ready":False,"game_build_ready":False}
    try:
        if a.exe:
            pe = PE32(a.exe.read_bytes())
            entry = pe.base+pe.entry
        else:
            entry = a.entry
        inv = audit(src,entry)
        for name in ("native_dispatch_entries","translation_units","skipped_functions","fallback_stubs","static_inventory_passed"):
            report[name] = inv[name]
        if not inv["static_inventory_passed"]:
            raise ValueError("Translation inventory failed: "+", ".join(inv["static_blockers"]))
        sdk = xcrun("--show-sdk-path")
        sdkver = xcrun("--show-sdk-version")
        cc = xcrun("--find","clang")
        libtool = xcrun("--find","libtool")
        ar = xcrun("--find","ar")
        version = subprocess.check_output([cc,"--version"],text=True)
        flags = ["-target",TARGET,"-isysroot",sdk,"-std=gnu11","-"+a.optimization,
                 "-g0","-fno-fast-math","-I",str(HEADER.parent)]
        report.update(compiler=version.splitlines()[0],sdk_version=sdkver,
                      optimization="-"+a.optimization,jobs=a.jobs)
        sdk_settings = pathlib.Path(sdk)/"SDKSettings.json"
        sdk_digest = sha(sdk_settings) if sdk_settings.is_file() else ""
        key = hashlib.sha256(json.dumps([cc,version,sdkver,sdk_digest,flags,sha(HEADER)]).encode()).hexdigest()[:20]
        cache = out/"objects"/key
        logs = out/"logs"
        cache.mkdir(parents=True,exist_ok=True)
        logs.mkdir(exist_ok=True)
        files = [src/"table.c",src/"stubs.c",*sorted(src.glob("tu_*.c"))]
        def compile_one(path):
            digest = inv["source_hashes"][path.name]
            obj = cache/(path.stem+"-"+digest+".o")
            if obj.is_file() and macho_ios_object(obj):
                return path.name,obj,True,0
            temp = obj.with_suffix(".tmp")
            temp.unlink(missing_ok=True)
            with (logs/(path.stem+".log")).open("wb") as log:
                rc = subprocess.run([cc,*flags,"-c",str(path),"-o",str(temp)],stdout=log,stderr=subprocess.STDOUT).returncode
            if rc or not macho_ios_object(temp) or sha(path)!=digest:
                temp.unlink(missing_ok=True)
                return path.name,None,False,rc or 1
            temp.replace(obj)
            return path.name,obj,False,0
        objects=[]
        print(f"iPhoneOS ARM64: compiling {len(files)} C files; jobs={a.jobs}",flush=True)
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
            futures=[pool.submit(compile_one,f) for f in files]
            for i,future in enumerate(concurrent.futures.as_completed(futures),1):
                name,obj,cached,rc=future.result()
                if rc:
                    report["failed_objects"].append({"file":name,"exit_code":rc})
                    print("FAILED",name,flush=True)
                else:
                    objects.append(obj)
                    report["compiled_objects"]+=1
                    report["cached_objects"]+=int(cached)
                if i%10==0 or i==len(files):
                    print(f"{i}/{len(files)} processed; {len(report['failed_objects'])} failed",flush=True)
                    write_json(out/"compile-report.json",report)
        if report["failed_objects"]:
            raise ValueError("Some units failed; inspect private logs locally")
        if not all(sha(f)==inv["source_hashes"][f.name] for f in files) or sha(src/"emit_report.json")!=inv["source_hashes"]["emit_report.json"]:
            raise ValueError("Generated inventory changed during compilation")
        archive=out/"libskyrim-engine-ios.a"
        tmp=out/"libskyrim-engine-ios.tmp.a"
        tmp.unlink(missing_ok=True)
        # Use a file list to avoid command-line limits for the full engine.
        filelist=out/"objects.txt"
        if any("\n" in str(obj) or "\r" in str(obj) for obj in objects):
            raise ValueError("Unsupported newline in object path")
        filelist.write_text("".join(str(obj)+"\n" for obj in sorted(objects)),encoding="utf-8")
        with (logs/"archive.log").open("wb") as log:
            rc=subprocess.run([libtool,"-static","-o",str(tmp),"-filelist",str(filelist)],stdout=log,stderr=subprocess.STDOUT).returncode
        if rc or not tmp.is_file():
            tmp.unlink(missing_ok=True)
            raise ValueError("Static archive creation failed; see private archive.log")
        with tmp.open("rb") as f:
            if f.read(8)!=b"!<arch>\n":
                raise ValueError("Unexpected archive format")
        members=subprocess.check_output([ar,"-t",str(tmp)],text=True).splitlines()
        members=[x.strip() for x in members if x.strip() and not x.startswith("__.SYMDEF")]
        if sorted(members)!=sorted(obj.name for obj in objects):
            raise ValueError("Static archive membership mismatch")
        tmp.replace(archive)
        report.update(archive_verified=True,archive_members=len(members),
                      archive_bytes=archive.stat().st_size,archive_sha256=sha(archive),
                      source_inventory_sha256=hashlib.sha256(json.dumps(inv["source_hashes"],sort_keys=True).encode()).hexdigest(),
                      entry_address=entry,compile_complete=True)
        print("PASS: iPhoneOS ARM64 static engine archive (not an IPA or executable)",flush=True)
    except (OSError,ValueError,subprocess.SubprocessError) as e:
        report["error"]=str(e)
        print("FAILED:",e,file=sys.stderr)
    finally:
        report["elapsed_seconds"]=round(time.monotonic()-start,1)
        write_json(out/"compile-report.json",report)
        print(json.dumps(report,indent=2),flush=True)
    return 0 if report["compile_complete"] else 1

if __name__=="__main__":
    sys.exit(main())
