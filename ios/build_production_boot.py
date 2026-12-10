#!/usr/bin/env python3
"""Build a private iPhoneOS production-entry preflight executable, never an IPA.

No guest execution or replacement authentication. The native application
checks the actual linked dispatch table, runtime registration and local data
environment; authorization remains an explicit unresolved boot dependency.
"""
import argparse
import hashlib
import json
import pathlib
import platform
import re
import subprocess
import sys
import tempfile
import plistlib
import zipfile
from startup_integration import startup_plan, header as startup_header, adapt_app, self_test as startup_self_test

from boot_fixture import write_header
from build_runtime_probe import ROOT, RT, H, M, I, SOURCES
from compile_arm64_ios import TARGET, xcrun
from compile_arm64_linux import sha, outside, write_json
from dependency_audit import import_items
from engine_validation import read_pe
from link_engine_ios import FRAMEWORKS, CORE_SYMBOLS, symbol_set, evidence_matches, expected_symbols
from translation_audit import audit

EXE_HASH = "d43f3de477ee751caf36c26ee0a20a06225c29c08dfd13c827b537b9ac56cbf2"
APP = r'''
#import <UIKit/UIKit.h>
#import "GameplayEnvironment.h"
#import "FNVIOSSurface.h"
#import "FNVNativeMedia.h"
#import "BootDiagnostics.h"
#include "host.h"
#include "ProductionInventory.h"
extern int rt_has_fn(uint32_t address);
extern const int rt_fn_count;

@interface ProductionController : UIViewController
@property(nonatomic,strong) FNVGameplayEnvironment *environment;
@property(nonatomic,strong) UILabel *status;
@end
@implementation ProductionController
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    FNVIOSMetalView *surface = [[FNVIOSMetalView alloc] initWithFrame:self.view.bounds];
    surface.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [self.view addSubview:surface];
    fnv_ios_attach_surface(surface);
    self.environment=[FNVGameplayEnvironment new];
    self.status=[UILabel new];
    self.status.numberOfLines=0;
    self.status.textColor=UIColor.whiteColor;
    self.status.textAlignment=NSTextAlignmentCenter;
    self.status.translatesAutoresizingMaskIntoConstraints=NO;
    [self.view addSubview:self.status];
    [NSLayoutConstraint activateConstraints:@[
        [self.status.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [self.status.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor],
        [self.status.widthAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.widthAnchor multiplier:0.9]
    ]];
    fnv_ios_boot_begin();
    fnv_ios_boot_stage("production_environment");
    NSError *error=nil;
    BOOL paths=[self.environment prepare:&error];
    fnv_ios_boot_stage("production_dispatch_inventory");
    BOOL dispatchOK=rt_fn_count==PRODUCTION_COUNT && rt_has_fn(PRODUCTION_ENTRY);
    unsigned missing=0;
    fnv_ios_boot_stage("production_import_registration");
    for(unsigned i=0;i<PRODUCTION_IMPORT_COUNT;i++) {
        if(!host_find_shim(production_imports[i].dll,production_imports[i].name))missing++;
    }
    NSString *message=[NSString stringWithFormat:
        @"Skyrim Native 0.8.2 — boot preflight\nDispatch: %@ (%d)\nNon-Steam import candidates missing: %u\n%@\nGame launch unavailable: supported authentication and runtime validation pending.",
        dispatchOK?@"OK":@"FAIL",rt_fn_count,missing,
        paths?[self.environment dataStatus]:(error.localizedDescription?:@"Environment unavailable")];
    self.status.text=message;
    fnv_ios_boot_stage("production_launch_blocked");
    // A registration check is not a behavior test. No original entry is called.
    fnv_ios_boot_finish(!paths||!dispatchOK||missing?82:81);
}
@end
@interface ProductionDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation ProductionDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window=[[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController=[ProductionController new];
    [self.window makeKeyAndVisible];
    return YES;
}
- (void)applicationDidBecomeActive:(UIApplication *)application {
    fnv_ios_set_active(YES);fnv_media_active(1);
}
- (void)applicationWillResignActive:(UIApplication *)application {
    fnv_ios_set_active(NO);fnv_media_active(0);
}
@end
int main(int argc,char **argv) {
    @autoreleasepool { return UIApplicationMain(argc,argv,nil,NSStringFromClass(ProductionDelegate.class)); }
}
'''

def link_evidence_ok(report, count):
    expected = dict(target=TARGET, archive_provenance_verified=True,
                    expected_guest_symbols=count, linked_guest_symbols=count,
                    missing_guest_symbols=0, missing_runtime_symbols=[],
                    entry_symbol_present=True, native_link_passed=True,
                    host_framework_link_verified=True, original_game_executed=False)
    return all(report.get(k)==v for k,v in expected.items())

def inventory_header(entry, count, imports):
    # Only non-authentication registrations are looked up. No shim is invoked.
    items=sorted({(dll,name) for _,dll,name in imports if not dll.startswith("steam_api")})
    for dll,name in items:
        if not re.fullmatch(r"[A-Za-z0-9_.-]+",dll) or not re.fullmatch(r"[A-Za-z0-9_@?$.#-]+",name):
            raise ValueError("Unexpected import name syntax")
    lines=[f"#define PRODUCTION_ENTRY 0x{entry:x}u",f"#define PRODUCTION_COUNT {count}",
           f"#define PRODUCTION_IMPORT_COUNT {len(items)}",
           "static const struct {const char *dll; const char *name;} production_imports[]={"]
    lines += ["{"+json.dumps(dll)+","+json.dumps(name)+"}," for dll,name in items]
    return "\n".join(lines+["{0,0}};",""])

def self_test():
    assert not link_evidence_ok({},3)
    h=inventory_header(0x401000,3,[("static","kernel32.dll","GetCurrentProcessId"),
                                  ("static","steam_api.dll","SteamAPI_Init")])
    assert "PRODUCTION_IMPORT_COUNT 1" in h and "SteamAPI_Init" not in h
    try:
        inventory_header(1,1,[("static","x.dll",'bad"name')])
    except ValueError:
        pass
    else:
        raise AssertionError("invalid import accepted")
    print("PASS: fail-closed evidence and non-authentication import inventory")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--self-test",action="store_true")
    p.add_argument("--startup-probe",action="store_true",help="Build private original-image preparation probe; not a playable game")
    p.add_argument("--retain-probe-ipa",action="store_true",help="Retain diagnostic IPA only when authorized to store derived engine")
    for name in ("exe","generated","archive","compile-report","link-report","out"):
        p.add_argument("--"+name,type=pathlib.Path)
    p.add_argument("--authorized-inputs",action="store_true")
    a=p.parse_args()
    if a.self_test:
        self_test();startup_self_test();return 0
    if platform.system()!="Darwin" or not a.authorized_inputs or not all((a.exe,a.generated,a.archive,a.compile_report,a.link_report,a.out)):
        p.error("Authorized private macOS build and all paths required")
    if a.retain_probe_ipa and not a.startup_probe:
        p.error("--retain-probe-ipa requires --startup-probe")
    out=a.out.resolve()
    if a.out.is_symlink() or not all(outside(out,x) for x in (ROOT,a.exe.resolve().parent,a.generated.resolve(),a.archive.resolve().parent,a.compile_report.resolve().parent,a.link_report.resolve().parent)):
        p.error("Output must be independent of repository and inputs")
    out.mkdir(parents=True,exist_ok=True)
    report=dict(version="0.10.0" if a.startup_probe else "0.8.2",target=TARGET,production_executable_linked=False,
                original_game_executed=False,authentication_verified=False,
                device_execution_verified=False,game_build_ready=False,ipa_created=False,
                blockers=["supported_authentication_not_established","production_guest_mapping_not_verified",
                          "tls_callbacks_and_dynamic_imports_not_verified","device_execution_not_verified"])
    try:
        data,pe=read_pe(a.exe)
        if hashlib.sha256(data).hexdigest()!=EXE_HASH:
            raise ValueError("Executable identity mismatch")
        entry=pe.base+pe.entry
        inv=audit(a.generated,entry)
        if not inv["static_inventory_passed"] or inv["native_dispatch_entries"]!=87198:
            raise ValueError("Invalid original translation inventory")
        source_digest=hashlib.sha256(json.dumps(inv["source_hashes"],sort_keys=True).encode()).hexdigest()
        archive_digest=sha(a.archive)
        expected=expected_symbols(a.generated)
        comp=json.loads(a.compile_report.read_text())
        link=json.loads(a.link_report.read_text())
        if not evidence_matches(comp,archive_digest,source_digest,entry,len(expected)) or not link_evidence_ok(link,len(expected)):
            raise ValueError("Prior compilation or linking evidence invalid")
        imports=import_items(pe)
        plan=startup_plan(pe) if a.startup_probe else None
        if plan:
            callbacks=plan['tls']['callbacks']
            report.update(startup_layout_validated=True,iat_slot_count=len(plan['iat_slots']),
                          steam_import_count=plan['authentication_import_count'],tls_template_bytes=plan['tls']['size'],
                          tls_zero_fill_bytes=plan['tls']['zero'],tls_callback_count=len(callbacks),
                          missing_tls_callback_symbols=sum('_g_'+format(v,'x') not in expected for v in callbacks),
                          native_mapping_executed=False,native_iat_binding_executed=False,runtime_import_tests_executed=False,entry_stack_prepared=False,resource_routing_executed=False,original_entry_called=False,entry_probe_executed=False,authentication_provider_available=False)
        report.update(archive_provenance_verified=True,previous_link_verified=True,
                      native_dispatch_entries=len(expected),tls_directory_present=bool(pe.directory(9)[0]),
                      delay_import_directory_present=bool(pe.directory(13)[0]),static_and_delay_import_count=len(imports))
        sdk=xcrun("--show-sdk-path")
        cc=xcrun("--find","clang")
        base=[cc,"-target",TARGET,"-isysroot",sdk]
        with tempfile.TemporaryDirectory(prefix="production-entry-",dir=out) as tmp:
            work=pathlib.Path(tmp)
            # Existing host build flags are preserved; synthetic entry points
            # and the probe controller are not linked or invoked.
            write_header(work/"BootFixture.h")
            (work/"ProductionInventory.h").write_text(inventory_header(entry,len(expected),imports))
            if plan:
                (work/"StartupInventory.h").write_text(startup_header(plan))
            app=work/"ProductionApp.m";app.write_text(adapt_app(APP) if plan else APP)
            sources=[s for s in SOURCES if s.name not in ("RuntimeProbe.c","RuntimeProbeApp.m")]+([I/"StartupGraphicsProbe.c"] if plan else [])+[app]
            objects=[]
            with (out/"production-link.log").open("wb") as log:
                for i,s in enumerate(sources):
                    obj=work/f"{i}.o"
                    flags=["-O1","-DFNV_GAME_SKYRIM","-DFNV_STRICT_AUDIO_CLOCK","-DFNV_IOS_BOOT_PROBE",
                           *[v for d in (work,RT,H,M,I) for v in ("-I",str(d))]]
                    if s==H/"d3d9_metal.m": flags+=["-DFNV_PROBE","-DFNV_IOS_RUNTIME_PROBE"]
                    flags+=["-fobjc-arc","-Wno-deprecated-declarations"] if s.suffix==".m" else ["-std=gnu11"]
                    subprocess.run(base+flags+["-c",str(s),"-o",str(obj)],stdout=log,stderr=subprocess.STDOUT,check=True)
                    objects.append(str(obj))
                binary=work/"SkyrimNativeProductionPreflight"
                subprocess.run(base+objects+["-Wl,-undefined,error","-Xlinker","-force_load","-Xlinker",str(a.archive.resolve())]+
                               [v for f in FRAMEWORKS for v in ("-framework",f)]+["-lz","-o",str(binary)],
                               stdout=log,stderr=subprocess.STDOUT,check=True)
            subprocess.run(["xcrun","lipo",str(binary),"-verify_arch","arm64"],check=True)
            build=subprocess.check_output(["xcrun","vtool","-show-build",str(binary)],text=True)
            if not re.search(r"^\s*platform\s+IOS\s*$",build,re.M):
                raise ValueError("Wrong executable platform")
            symbols=symbol_set(subprocess.check_output([xcrun("--find","nm"),"-gU",str(binary)],text=True))
            missing=expected-symbols
            report.update(linked_guest_symbols=len(expected&symbols),missing_guest_symbols=len(missing))
            if missing or not (CORE_SYMBOLS|{"_main","_g_"+format(entry,"x")})<=symbols:
                raise ValueError("Production executable symbol coverage incomplete")
            if sha(a.archive)!=archive_digest:
                raise ValueError("Archive changed during linking")
            report.update(production_executable_linked=True,executable_bytes=binary.stat().st_size)
            if a.retain_probe_ipa:
                info=plistlib.loads((I/"RuntimeProbe-Info.plist").read_bytes())
                info.update(CFBundleExecutable="SkyrimNativeStartupProbe",
                            CFBundleIdentifier="org.skyrimnative.startupprobe",
                            CFBundleName="Skyrim Startup Probe",
                            CFBundleDisplayName="Skyrim Startup Probe",
                            CFBundleShortVersionString="0.10.0",CFBundleVersion="27")
                ipa=out/"SkyrimNative-StartupProbe.ipa"
                temporary=out/"SkyrimNative-StartupProbe.tmp"
                prefix="Payload/SkyrimNativeStartupProbe.app/"
                try:
                    with zipfile.ZipFile(temporary,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=3,allowZip64=True) as z:
                        z.write(binary,prefix+"SkyrimNativeStartupProbe")
                        z.writestr(prefix+"Info.plist",plistlib.dumps(info))
                    temporary.replace(ipa)
                finally:
                    temporary.unlink(missing_ok=True)
                report.update(ipa_created=True,ipa_kind="private_startup_diagnostics_not_game",ipa_sha256=sha(ipa),ipa_bytes=ipa.stat().st_size)
            # The executable is never run by CI; no original game files are packaged.
    except (ValueError,OSError,subprocess.SubprocessError) as e:
        report["error"]=str(e)
        print("Production build failed; see private diagnostic log.",file=sys.stderr)
    finally:
        write_json(out/"production-boot-report.json",report)
        print(json.dumps(report,indent=2))
    return 0 if report["production_executable_linked"] and not report.get("error") and (not a.retain_probe_ipa or report["ipa_created"]) else 1

if __name__=="__main__":
    sys.exit(main())
