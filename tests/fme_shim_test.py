"""The MacBeth side of the FNV-MacExtension bridge (upstream/recomp/host/fme_macbeth_shim.c).

Compiles the real shim with the real host runtime headers (no game inputs) and checks the two
contracts the 18 upstream/fme/*.c units rely on: the Ghidra register file with its shift-register
x87 pop, and the host-function table plus guest_call's ESP-only save.
"""
import shutil
import subprocess
import tempfile
from pathlib import Path

from native_test_toolchain import COMPILER, PLATFORM_FLAGS, LIBRARIES

root = Path(__file__).resolve().parents[1]
recomp = root / 'upstream/recomp'
host = recomp / 'host'

with tempfile.TemporaryDirectory(prefix='fnv-fme-shim-') as temp:
    binary = Path(temp) / 'fme-shim-test'
    subprocess.run(
        [
            *COMPILER,
            *PLATFORM_FLAGS,
            '-std=gnu11',
            '-O1',
            '-Wall',
            '-Wextra',
            '-Werror',
            '-DWITH_FME',
            '-I', str(root / 'macos'),
            '-I', str(recomp),
            '-I', str(host),
            str(root / 'tests/fme_shim_test.c'),
            str(host / 'fme_macbeth_shim.c'),
            *LIBRARIES,
            '-o', str(binary),
        ],
        check=True,
    )
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    print(result.stdout.strip())
    if result.returncode:
        if result.stderr.strip():
            print(result.stderr.strip(), flush=True)
        raise SystemExit(f'FME shim tests failed (exit {result.returncode})')
