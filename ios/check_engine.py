#!/usr/bin/env python3
"""iPhone SDK compile gate plus host inventory; never links or executes Skyrim."""
import argparse
import json
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
RT = ROOT/"upstream/recomp"
HOST = RT/"host"
MAC = ROOT/"macos"
CORE = [RT/"rt_dispatch.c", *(HOST/p for p in
        ("sm2msl.c", "d3d9.c", "xaudio2.c", "d3d9_metal.m", "dshow.m"))]
SHARED = [MAC/p for p in ("FNVDisplay.c", "FNVPad.c", "FNVNativeMedia.m",
          "FNVNativeVideo.m", "FNVXAudioMixer.c", "FNVAudioMixer.c",
          "FNVAppleFG.m", "FNVLSFG.m")]
# Deliberately exclude the desktop mtld3d backend from readiness criteria.
# Optional fallback needs its own dependencies; this is a native compilation path.
INVENTORY = sorted(set(HOST.glob("*.c")) -
                   {HOST/p for p in ("d3d9_null.c", "fallback.c", "shims_xlive.c",
                                      "d3d9_mtld3d.c")} - set(CORE))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--logs", required=True, type=pathlib.Path)
    args = parser.parse_args()
    args.logs.mkdir(parents=True, exist_ok=True)
    sdk = subprocess.check_output(
        ["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    rows = []
    with tempfile.TemporaryDirectory(prefix="ios-native-") as work:
        for i, p in enumerate(CORE + SHARED + INVENTORY):
            obj = pathlib.Path(work)/f"{i}.o"
            cmd = ["xcrun", "--sdk", "iphoneos", "clang",
                   "-target", "arm64-apple-ios18.0", "-isysroot", sdk,
                   "-O1", "-DFNV_GAME_SKYRIM",
                   "-I", str(RT), "-I", str(HOST), "-I", str(MAC)]
            cmd += (["-fobjc-arc", "-Wno-deprecated-declarations"] if p.suffix == ".m"
                    else ["-std=gnu11"])
            proc = subprocess.run(cmd+["-c", str(p), "-o", str(obj)],
                                  capture_output=True, text=True)
            out = proc.stdout + proc.stderr
            ok = False
            if proc.returncode == 0:
                arch = subprocess.run(["xcrun", "lipo", str(obj), "-verify_arch", "arm64"],
                                      capture_output=True, text=True)
                out += arch.stdout + arch.stderr
                ok = arch.returncode == 0
            name = p.relative_to(ROOT).as_posix()
            scope = "core" if p in CORE else "shared" if p in SHARED else "inventory"
            rows.append(dict(source=name, scope=scope, compiled=proc.returncode == 0,
                             arm64_verified=ok))
            (args.logs/f"{i:02d}-{p.stem}.log").write_text(out, encoding="utf-8")
            print(f"{'PASS' if ok else 'BLOCKED'} [{scope}] {name}", flush=True)
            if not ok:
                print("\n".join(out.splitlines()[:15]), flush=True)
    report = dict(target="arm64-apple-ios18.0", scope="source_compile_only",
                  modules=rows, game_link_verified=False, gameplay_verified=False)
    (args.logs/"engine-compile.json").write_text(json.dumps(report,indent=2)+"\n")
    for scope in ("core", "shared", "inventory"):
        group = [r for r in rows if r["scope"] == scope]
        print(f"{scope}: {sum(r['arm64_verified'] for r in group)}/{len(group)}")
    return 0 if all(r["arm64_verified"] for r in rows if r["scope"]=="core") else 1


if __name__ == "__main__":
    raise SystemExit(main())
