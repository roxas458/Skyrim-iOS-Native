"""input_script_tap_buffered: the script tap a polling read and the buffered DirectInput queue both see.

Compiles the real host/input.c (no game inputs) and checks the two-read counter, the queued
0x80 / 0x00 keyboard events, the mouse-button case and that holds and disabled keys are unchanged.
"""
import subprocess
import tempfile
from pathlib import Path

from native_test_toolchain import COMPILER, PLATFORM_FLAGS, LIBRARIES

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='fnv-input-tap-') as temp:
    binary = Path(temp) / 'input-tap-test'
    subprocess.run(
        [
            *COMPILER, *PLATFORM_FLAGS, '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror',
            '-I', str(root / 'upstream/recomp/host'),
            str(root / 'tests/input_tap_buffered_test.c'),
            str(root / 'upstream/recomp/host/input.c'),
            *LIBRARIES, '-o', str(binary),
        ],
        check=True,
    )
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    print(result.stdout.strip())
    if result.returncode:
        if result.stderr.strip():
            print(result.stderr.strip(), flush=True)
        raise SystemExit(f'input tap tests failed (exit {result.returncode})')
