"""Phase 3: the DLL / native-binary classifier inside macos/FNVModManager.m.

FNVModManager.m is a large AppKit window controller, so this suite extracts the classifier block
(its own `#pragma mark` region: FNVIsHiddenFileName .. FNVTreeContainsDLL) and compiles it verbatim
against a small harness. That keeps the code under test byte-identical to the shipped source while
needing neither AppKit nor a game install.

Covers the three verdicts the mod list distinguishes:
  * an x86 DLL/ASI FME does not provide        -> "cannot run" (hasX86Dll)
  * an extender DLL FME supplies natively      -> classified as provided, not a warning
  * a native Data/FME/Plugins/*.dylib          -> recognised as an FME plugin
and, in a second compile without WITH_FME-style availability, that every DLL is an x86 binary again.
"""
import re
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
macos = root / 'macos'

START = '// A file hidden with MO2'
END = '// Counts tracked files under a directory (overwrite/)'


def extract_classifier():
    source = (macos / 'FNVModManager.m').read_text()
    start = source.index(START)
    end = source.index(END)
    return source[start:end]


CLASSIFIER_PRELUDE = """
#import <Foundation/Foundation.h>
#include <string.h>
#include <stdio.h>
// The classifier itself only needs Foundation; the extension availability flag it consults is
// defined by the harness below.
int fme_macbeth_compat_available(void);
static BOOL FNVIsDirectory(NSString *path) {
    BOOL isDir = NO;
    if (path.length == 0) return NO;
    return [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&isDir] && isDir;
}
"""

HARNESS = r'''
#import <Foundation/Foundation.h>
#include <string.h>
#include <stdio.h>

// The extension is "compiled in" for the FME half of the suite and absent for the other half.
static int gFmeAvailable;
int fme_macbeth_compat_available(void) { return gFmeAvailable; }

static NSUInteger gChecks, gFailures;
static void FNVCheck(BOOL ok, NSString *label) {
    gChecks++;
    if (!ok) gFailures++;
    printf("%s: %s\n", ok ? "PASS" : "FAIL", label.UTF8String);
}

static NSString *gRoot;
static NSString *FNVWrite(NSString *relative) {
    NSString *path = [gRoot stringByAppendingPathComponent:relative];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent
                            withIntermediateDirectories:YES attributes:nil error:NULL];
    [@"" writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    return path;
}

int main(void) {
    @autoreleasepool {
        gRoot = [NSTemporaryDirectory() stringByAppendingPathComponent:
                    [NSString stringWithFormat:@"fnv-binary-classify-%@", NSUUID.UUID.UUIDString]];
        [NSFileManager.defaultManager createDirectoryAtPath:gRoot withIntermediateDirectories:YES
                                                 attributes:nil error:NULL];

        // ---- 1. a plain asset mod ----
        NSString *assets = [gRoot stringByAppendingPathComponent:@"assets"];
        FNVWrite(@"assets/textures/skin.dds");
        FNVWrite(@"assets/SomeMod.esp");
        NSArray<NSString *> *provided = nil, *unprovided = nil;
        BOOL dylib = YES;
        FNVClassifyModBinaries(assets, &provided, &unprovided, &dylib);
        FNVCheck(provided.count == 0 && unprovided.count == 0 && !dylib,
                 @"an asset-only mod has no native binaries");
        FNVCheck(!FNVTreeContainsDLL(assets), @"an asset-only mod is not flagged");

        // ---- 2. an x86 DLL FME does not provide ----
        NSString *x86 = [gRoot stringByAppendingPathComponent:@"x86"];
        FNVWrite(@"x86/NVTF.dll");
        FNVWrite(@"x86/plugins/StewieTweaks.asi");
        FNVClassifyModBinaries(x86, &provided, &unprovided, &dylib);
        FNVCheck(provided.count == 0 && unprovided.count == 2, @"unprovided DLL and ASI are collected");
        FNVCheck([unprovided containsObject:@"NVTF.dll"] &&
                     [unprovided containsObject:@"plugins/StewieTweaks.asi"],
                 @"unprovided entries keep their relative paths");
        FNVCheck(FNVTreeContainsDLL(x86), @"an unprovided x86 DLL sets hasX86Dll");

        // ---- 3. extender DLLs FME supplies natively (only when it is compiled in) ----
        NSString *extenders = [gRoot stringByAppendingPathComponent:@"extenders"];
        FNVWrite(@"extenders/nvse_1_4.dll");
        FNVWrite(@"extenders/nvse_steam_loader.dll");
        FNVWrite(@"extenders/nvse_loader.exe");
        FNVWrite(@"extenders/jip_nvse.dll");
        FNVWrite(@"extenders/johnnyguitar.dll");
        FNVWrite(@"extenders/mcm.dll");
        FNVWrite(@"extenders/ui_organizer.dll");
        FNVWrite(@"extenders/Data/FNV/Plugins/unused.txt");
        gFmeAvailable = 0;
        FNVClassifyModBinaries(extenders, &provided, &unprovided, &dylib);
        // nvse_loader.exe is a launcher, not a DLL that loads into the game, so without FME it is
        // simply ignored (not an incompatible plugin); the six DLLs are all unprovided.
        FNVCheck(provided.count == 0 && unprovided.count == 6,
                 @"without the extension every extender DLL is unprovided");
        FNVCheck(![unprovided containsObject:@"nvse_loader.exe"],
                 @"a bare .exe launcher is not an incompatible DLL");
        FNVCheck(FNVTreeContainsDLL(extenders), @"...and the mod is flagged");

        gFmeAvailable = 1;
        FNVClassifyModBinaries(extenders, &provided, &unprovided, &dylib);
        FNVCheck(unprovided.count == 0, @"with FME, no extender binary is unprovided");
        FNVCheck(provided.count == 7, @"with FME, all seven extender binaries are provided");
        FNVCheck([provided containsObject:@"nvse_1_4.dll  (xNVSE)"],
                 @"xNVSE's loader is annotated with the component");
        FNVCheck([provided containsObject:@"jip_nvse.dll  (JIP LN NVSE (partial))"],
                 @"JIP LN is annotated as partial");
        FNVCheck([provided containsObject:@"johnnyguitar.dll  (JohnnyGuitar NVSE (partial))"],
                 @"JohnnyGuitar is annotated as partial");
        FNVCheck([provided containsObject:@"mcm.dll  (The Mod Configuration Menu)"],
                 @"MCM is annotated");
        FNVCheck([provided containsObject:@"ui_organizer.dll  (UI Organizer (menu extensions))"],
                 @"UIO is annotated");
        FNVCheck([provided containsObject:@"nvse_loader.exe  (xNVSE)"],
                 @"nvse_loader.exe is provided by FME too");
        FNVCheck(!FNVTreeContainsDLL(extenders), @"a fully FME-covered mod is not flagged");

        // ---- 4. a mixed mod: one FME-provided DLL and one x86 DLL ----
        NSString *mixed = [gRoot stringByAppendingPathComponent:@"mixed"];
        FNVWrite(@"mixed/mcm.dll");
        FNVWrite(@"mixed/NVTF.dll");
        FNVClassifyModBinaries(mixed, &provided, &unprovided, &dylib);
        FNVCheck(provided.count == 1 && unprovided.count == 1 &&
                     [unprovided containsObject:@"NVTF.dll"],
                 @"a mixed mod reports only the unprovided DLL");
        FNVCheck(FNVTreeContainsDLL(mixed), @"...and stays flagged");

        // ---- 5. native FME .dylib plugins ----
        NSString *native = [gRoot stringByAppendingPathComponent:@"native"];
        FNVWrite(@"native/FME/Plugins/MyPlugin.dylib");
        FNVWrite(@"native/FME/Plugins/Another.dylib");
        FNVWrite(@"native/SomeMod.esp");
        FNVClassifyModBinaries(native, &provided, &unprovided, &dylib);
        FNVCheck(dylib, @"Data/FME/Plugins/*.dylib is recognised as a native FME plugin");
        FNVCheck(provided.count == 0 && unprovided.count == 0,
                 @"...and is neither unprovided nor a provided DLL");
        FNVCheck(!FNVTreeContainsDLL(native), @"a native-FME-plugin mod is not flagged");
        gFmeAvailable = 0;
        FNVClassifyModBinaries(native, &provided, &unprovided, &dylib);
        FNVCheck(!dylib, @"without FME, Data/FME/Plugins/*.dylib is not reported as an FME plugin");
        gFmeAvailable = 1;

        // Case-insensitive folders, as on a case-insensitive volume.
        NSString *lower = [gRoot stringByAppendingPathComponent:@"lower"];
        FNVWrite(@"lower/fme/plugins/lower.dylib");
        FNVClassifyModBinaries(lower, &provided, &unprovided, &dylib);
        FNVCheck(dylib, @"the FME/Plugins check is case-insensitive");

        // A .dylib outside FME/Plugins is not an FME plugin (and is not an x86 DLL either).
        NSString *stray = [gRoot stringByAppendingPathComponent:@"stray"];
        FNVWrite(@"stray/libSomething.dylib");
        FNVClassifyModBinaries(stray, &provided, &unprovided, &dylib);
        FNVCheck(!dylib && unprovided.count == 0, @"a .dylib outside FME/Plugins is ignored");

        // ---- 6. hidden files are invisible to the classifier, exactly as to the VFS ----
        NSString *hidden = [gRoot stringByAppendingPathComponent:@"hidden"];
        FNVWrite(@"hidden/NVTF.dll.mohidden");
        FNVWrite(@"hidden/FME/Plugins/Hidden.dylib.mohidden");
        FNVClassifyModBinaries(hidden, &provided, &unprovided, &dylib);
        FNVCheck(unprovided.count == 0 && !dylib, @".mohidden files are skipped");
        FNVCheck(!FNVTreeContainsDLL(hidden), @"a hidden DLL does not flag the mod");

        // ---- 7. a missing directory and a nil report are handled ----
        FNVClassifyModBinaries([gRoot stringByAppendingPathComponent:@"nope"], &provided, &unprovided,
                               &dylib);
        FNVCheck(provided.count == 0 && unprovided.count == 0 && !dylib,
                 @"a missing mod folder yields an empty classification");
        FNVClassifyModBinaries(assets, NULL, NULL, NULL);
        FNVCheck(YES, @"a NULL report is accepted");

        // ---- 8. the FME/Plugins folder is Data content for the archive installer ----
        // (FNVKnownDataDirNames / FNVKnownDataExtensions are checked textually by the driver.)

        [NSFileManager.defaultManager removeItemAtPath:gRoot error:NULL];
        printf("\n%lu checks, %lu failures\n", (unsigned long)gChecks, (unsigned long)gFailures);
        return gFailures == 0 ? 0 : 1;
    }
}
'''


def run_suite(work, name, source):
    binary = work / name
    subprocess.run(
        [
            'xcrun', 'clang',
            '-fobjc-arc',
            '-O1',
            '-Wall',
            '-Wextra',
            '-Werror',
            '-Wno-unused-function',   # the extracted block carries neighbours the harness does not call
            '-I', str(macos),
            '-framework', 'Foundation',
            str(source),
            '-o', str(binary),
        ],
        check=True,
    )
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    print(result.stdout.strip())
    if result.returncode:
        if result.stderr.strip():
            print(result.stderr.strip(), flush=True)
        raise SystemExit(f'{name} failed (exit {result.returncode})')


def main():
    source = (macos / 'FNVModManager.m').read_text()

    # The installer's Data-root detection must accept FME/Plugins content, or an archive carrying
    # only native .dylib plugins would normalise to "nothing to install".
    dirs = re.search(r'FNVKnownDataDirNames\(void\) \{.*?\n\}', source, re.S).group(0)
    exts = re.search(r'FNVKnownDataExtensions\(void\) \{.*?\n\}', source, re.S).group(0)
    assert '"fme"' in dirs, 'FNVKnownDataDirNames must list "fme"'
    assert '"dylib"' in exts, 'FNVKnownDataExtensions must list "dylib"'
    print('PASS: Data-root detection accepts FME/Plugins (fme + dylib)')
    assert 'hasPrefix:@"fme/plugins/"' in source, 'the classifier must gate .dylib on FME/Plugins/'
    print('PASS: only Data/FME/Plugins/*.dylib counts as a native FME plugin')

    with tempfile.TemporaryDirectory(prefix='fnv-binary-classify-') as temp:
        work = Path(temp)
        harness = work / 'classifier.m'
        harness.write_text(CLASSIFIER_PRELUDE + extract_classifier() + HARNESS)
        run_suite(work, 'classifier-test', harness)


if __name__ == '__main__':
    main()