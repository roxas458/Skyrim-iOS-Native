#!/usr/bin/env python3
"""Private ARM64 Linux compile-only check; does not execute or package game code."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import time

from pe_metadata import PE32
from translation_audit import audit

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = ROOT / "upstream/recomp/rt.h"

def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def elf_arm64(path):
    with path.open("rb") as f:
        h = f.read(64)
    return (len(h) == 64 and h[:6] == b"\x7fELF\x02\x01"
            and struct.unpack_from("<HH", h, 16) == (1, 183))

def write_json(path, value):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    tmp.replace(path)

def outside(a, b):
    return a != b and a not in b.parents and b not in a.parents

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--generated", required=True, type=pathlib.Path)
    entry = p.add_mutually_exclusive_group(required=True)
    entry.add_argument("--exe", type=pathlib.Path)
    entry.add_argument("--entry", type=lambda x: int(x, 0), help="Independent synthetic fixture entry")
    p.add_argument("--out", required=True, type=pathlib.Path)
    p.add_argument("--jobs", type=int, default=2)
    a = p.parse_args()
    if not 1 <= a.jobs <= 16:
        p.error("--jobs must be 1..16")
    if a.generated.is_symlink() or a.out.is_symlink():
        p.error("Symlinked input/output directory is not supported")
    src, out = a.generated.resolve(), a.out.resolve()
    if not all(outside(out, x) for x in (ROOT, src)) or (a.exe and not outside(out, a.exe.resolve().parent)):
        p.error("Output must be outside repository, input and game directories")
    out.mkdir(parents=True, exist_ok=True)
    report = {"target":"aarch64-linux-gnu", "compile_only":True,
              "native_dispatch_entries":0, "translation_units":0,
              "compiled_objects":0, "cached_objects":0, "failed_objects":[],
              "combined_object_verified":False, "compile_complete":False,
              "original_game_executed":False, "ios_build_ready":False,
              "authentication_verified":False, "game_build_ready":False}
    start = time.monotonic()
    try:
        if a.exe:
            pe = PE32(a.exe.read_bytes())
            entry_addr = pe.base + pe.entry
        else:
            entry_addr = a.entry
        inv = audit(src, entry_addr)
        report.update(native_dispatch_entries=inv["native_dispatch_entries"],
                      translation_units=inv["translation_units"],
                      skipped_functions=inv["skipped_functions"],
                      fallback_stubs=inv["fallback_stubs"],
                      static_inventory_passed=inv["static_inventory_passed"])
        if not inv["static_inventory_passed"]:
            raise ValueError("Translation inventory failed: " + ", ".join(inv["static_blockers"]))
        cc = shutil.which("aarch64-linux-gnu-gcc")
        ld = shutil.which("aarch64-linux-gnu-ld")
        if not cc or not ld:
            raise ValueError("Install gcc-aarch64-linux-gnu and binutils-aarch64-linux-gnu")
        version = subprocess.check_output([cc, "--version"], text=True).splitlines()[0]
        flags = ["-std=gnu11", "-O0", "-g0", "-fPIC", "-I", str(HEADER.parent)]
        report.update(compiler=version, optimization="-O0", jobs=a.jobs)
        # Separate cache for each toolchain, header and flag configuration.
        key = hashlib.sha256(json.dumps([cc, version, flags, sha(HEADER)]).encode()).hexdigest()[:20]
        cache = out / "objects" / key
        logs = out / "logs"
        cache.mkdir(parents=True, exist_ok=True)
        logs.mkdir(exist_ok=True)
        files = [src/"table.c", src/"stubs.c", *sorted(src.glob("tu_*.c"))]
        def compile_one(path):
            digest = inv["source_hashes"][path.name]
            obj = cache / (path.stem + "-" + digest + ".o")
            log = logs / (path.stem + ".log")
            if obj.is_file() and elf_arm64(obj):
                return path.name, obj, True, 0
            temp = obj.with_suffix(".tmp")
            temp.unlink(missing_ok=True)
            with log.open("wb") as f:
                rc = subprocess.run([cc, *flags, "-c", str(path), "-o", str(temp)],
                                    stdout=f, stderr=subprocess.STDOUT).returncode
            if rc or not temp.is_file() or not elf_arm64(temp):
                temp.unlink(missing_ok=True)
                return path.name, None, False, rc or 1
            if sha(path) != digest:
                temp.unlink(missing_ok=True)
                return path.name, None, False, 2
            temp.replace(obj)
            return path.name, obj, False, 0
        objects = []
        print(f"ARM64 Linux: compiling {len(files)} C files; jobs={a.jobs}", flush=True)
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
            futures = {pool.submit(compile_one, f): f for f in files}
            for i, future in enumerate(concurrent.futures.as_completed(futures), 1):
                name, obj, cached, rc = future.result()
                if rc:
                    report["failed_objects"].append({"file":name,"exit_code":rc})
                    print(f"FAILED {name}; see local logs", flush=True)
                else:
                    objects.append(obj)
                    report["compiled_objects"] += 1
                    report["cached_objects"] += int(cached)
                if i % 10 == 0 or i == len(files):
                    print(f"{i}/{len(files)} processed; {len(report['failed_objects'])} failed", flush=True)
                    write_json(out/"compile-report.json", report)
        if report["failed_objects"]:
            raise ValueError("Some translation units failed; see private logs")
        # A relocatable object checks cross-unit definitions, not host imports.
        combined = out/"engine-arm64-linux.o"
        temp = out/"engine-arm64-linux.tmp"
        temp.unlink(missing_ok=True)
        with (logs/"link.log").open("wb") as log:
            rc = subprocess.run([ld, "-r", "-o", str(temp), *map(str, sorted(objects))],
                                stdout=log, stderr=subprocess.STDOUT).returncode
        if rc or not temp.is_file() or not elf_arm64(temp):
            temp.unlink(missing_ok=True)
            raise ValueError("Relocatable link failed; see private link.log")
        temp.replace(combined)
        report.update(combined_object_verified=True, compile_complete=True,
                      combined_bytes=combined.stat().st_size)
        print("PASS: ARM64 Linux relocatable engine object (not iOS, not executable)")
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        report["error"] = str(e)
        print("FAILED:", e, file=sys.stderr)
    finally:
        report["elapsed_seconds"] = round(time.monotonic()-start, 1)
        write_json(out/"compile-report.json", report)
        print(json.dumps(report, indent=2), flush=True)
        print("Private output:", out, flush=True)
    return 0 if report["compile_complete"] else 1

if __name__ == "__main__":
    sys.exit(main())
