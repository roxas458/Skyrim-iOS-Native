"""Phase 3B: portable .macbethlist.json IO, FOMOD choice replay and external modlist inspection.

Compiles macos/FNVModlistIO.m + macos/FNVFomodInstaller.m + macos/FNVNexusClient.m together with
tests/modlist_io_test.m and runs the synthetic suite. 100% offline: fixtures live in a scratch
directory, .wabbajack packages are packed with /usr/bin/bsdtar, and no HTTP request is made.

Phase 3 adds a second build that sees upstream/recomp/host/fme_macbeth_shim.h, so the FME-aware
compatibility verdicts (xNVSE / MCM / UIO provided natively, JIP LN and JohnnyGuitar partial) are
exercised next to the plain ones every other game keeps.
"""
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
macos = root / 'macos'
host = root / 'upstream/recomp/host'

# A minimal stand-in for the shim: the same enum/struct/prototype FNVModlistIO.m includes, and an
# "available" answer. Linking the real shim would drag in the whole guest runtime, and the only thing
# this suite needs from it is the answer to "is the extension compiled in?".
FME_STUB = '''\
enum {
    FME_MACBETH_COMPAT_UNAVAILABLE = -1, FME_MACBETH_COMPAT_PLAIN = 0, FME_MACBETH_COMPAT_OK = 1,
    FME_MACBETH_COMPAT_PARTIAL = 2, FME_MACBETH_COMPAT_NO = 3,
};
typedef struct {
    int status;
    int scripts, commands, calls;
    int missing, missing_calls;
    char report[4096];
} FmeMacbethCompat;
int fme_macbeth_compat_available(void);
int fme_macbeth_compat_scan_plugin(const char *plugin_path, FmeMacbethCompat *out);
int fme_macbeth_compat_last_run(const char *tsv_path, const char *mod, char *report, size_t cap);

int fme_macbeth_compat_available(void) { return 1; }
int fme_macbeth_compat_scan_plugin(const char *plugin_path, FmeMacbethCompat *out) {
    (void)plugin_path;
    if (out) { out->status = FME_MACBETH_COMPAT_UNAVAILABLE; }
    return 0;
}
int fme_macbeth_compat_last_run(const char *tsv_path, const char *mod, char *report, size_t cap) {
    (void)tsv_path; (void)mod;
    if (report && cap) report[0] = 0;
    return 0;
}
'''


def build_and_run(work, name, includes, sources):
    binary = work / name
    subprocess.run(
        [
            'xcrun', 'clang',
            '-fobjc-arc',
            '-O1',
            '-Wall',
            '-Wextra',
            '-Werror',
            *[arg for inc in includes for arg in ('-I', str(inc))],
            '-I', str(macos),
            '-framework', 'AppKit',
            '-framework', 'Foundation',
            *[str(s) for s in sources],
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
    with tempfile.TemporaryDirectory(prefix='fnv-modlist-io-') as temp:
        work = Path(temp)
        sources = [macos / 'FNVModlistIO.m', macos / 'FNVFomodInstaller.m', macos / 'FNVNexusClient.m',
                   root / 'tests/modlist_io_test.m']

        print('--- without the native extension (Fallout 3 / Oblivion / Skyrim / --legacy-script-ext) ---')
        build_and_run(work, 'modlist-io-test', [], sources)

        print('--- with the native FNV-Mac-Extension ---')
        shim_include = work / 'fme_include'
        shim_include.mkdir()
        (shim_include / 'fme_macbeth_shim.h').write_text(FME_STUB.split('int fme_macbeth_compat_available(void) {')[0])
        stub_source = work / 'fme_shim_stub.c'
        stub_source.write_text('int fme_macbeth_compat_available(void) { return 1; }\n')
        build_and_run(work, 'modlist-io-test-fme', [shim_include], sources + [stub_source])


if __name__ == '__main__':
    main()