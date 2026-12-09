#!/usr/bin/env python3
"""Link real MacBeth host with a multi-entry synthetic table and native UIKit app."""
import argparse
import pathlib
import subprocess
import tempfile
from recompile_suite import generate
from boot_fixture import write_header

ROOT=pathlib.Path(__file__).resolve().parents[1]
RT=ROOT/"upstream/recomp"
H=RT/"host"
M=ROOT/"macos"
I=ROOT/"ios"
# Explicitly select the in-tree renderer. No desktop DLL, interpreter,
# game files, externally generated code or Steam credentials are inputs.
EXCLUDE={"d3d9_null.c","fallback.c","shims_xlive.c","d3d9_mtld3d.c"}
SOURCES=[RT/"rt_dispatch.c",*(p for p in sorted(H.glob("*.c")) if p.name not in EXCLUDE),
         H/"dshow.m",H/"d3d9_metal.m",
         *(M/p for p in ("FNVDisplay.c","FNVPad.c","FNVNativeMedia.m",
              "FNVNativeVideo.m","FNVXAudioMixer.c","FNVAudioMixer.c",
              "FNVAppleFG.m","FNVLSFG.m")),
         I/"FNVIOSSurface.m",I/"GameplayEnvironment.m",I/"BootDiagnostics.m",I/"RuntimeProbe.c",I/"RuntimeProbeApp.m"]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out",required=True,type=pathlib.Path)
    parser.add_argument("--fixture-archive",type=pathlib.Path,help="CI archive of independent synthetic suite only; never original game code")
    args=parser.parse_args()
    args.out.parent.mkdir(parents=True,exist_ok=True)
    sdk=subprocess.check_output(["xcrun","--sdk","iphoneos","--show-sdk-path"],text=True).strip()
    base=["xcrun","--sdk","iphoneos","clang","-target","arm64-apple-ios18.0","-isysroot",sdk]
    with tempfile.TemporaryDirectory(prefix="native-runtime-") as work:
        objects=[]
        generated=generate(pathlib.Path(work)/"fixture")
        write_header(pathlib.Path(work)/"BootFixture.h")
        for i,p in enumerate(SOURCES+([] if args.fixture_archive else sorted(generated.glob("*.c")))):
            obj=pathlib.Path(work)/f"{i}.o"
            flags=["-O1","-DFNV_GAME_SKYRIM","-DFNV_STRICT_AUDIO_CLOCK","-DFNV_IOS_BOOT_PROBE","-I",work,"-I",str(RT),"-I",str(H),"-I",str(M),"-I",str(I)]
            if p==H/"d3d9_metal.m":
                flags+=["-DFNV_PROBE","-DFNV_IOS_RUNTIME_PROBE"]
            flags+=(["-fobjc-arc","-Wno-deprecated-declarations"] if p.suffix==".m" else ["-std=gnu11"])
            label=p.relative_to(ROOT) if p.is_relative_to(ROOT) else pathlib.Path("generated")/p.name
            print("Compile",label,flush=True)
            subprocess.run(base+flags+["-c",str(p),"-o",str(obj)],check=True)
            objects.append(str(obj))
        if args.fixture_archive:
            objects.append(str(args.fixture_archive.resolve()))
        frameworks=("UIKit","Foundation","Metal","MetalFX","QuartzCore","CoreGraphics",
                    "AVFoundation","AudioToolbox","CoreAudio","CoreVideo","CoreMedia",
                    "ImageIO","UniformTypeIdentifiers","GameController","CoreHaptics",
                    "Vision","VideoToolbox","IOSurface","Security","SystemConfiguration")
        subprocess.run(base+objects+[v for f in frameworks for v in ("-framework",f)]
                       +["-lz","-o",str(args.out)],check=True)
    print("Linked full host sources with three recompiled synthetic entry points and real dispatch; no gameplay or device execution")
if __name__=="__main__":
    main()
