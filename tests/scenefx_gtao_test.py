import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
host = root / "upstream/recomp/host"
with tempfile.TemporaryDirectory(prefix="fnv-scenefx-gtao-") as temp:
    binary = Path(temp) / "scenefx-gtao-test"
    subprocess.run(
        [
            "xcrun", "clang", "-O1", "-Wall", "-Wextra", "-fobjc-arc",
            "-I", str(root / "macos"),
            "-I", str(host),
            str(root / "tests/scenefx_gtao_test.m"),
            str(root / "macos/FNVSceneFX.m"),
            str(root / "macos/FNVDisplay.c"),
            "-framework", "Foundation",
            "-framework", "Metal",
            "-lm",
            "-o", str(binary),
        ],
        check=True,
    )
    res = subprocess.run([str(binary)], timeout=45)
    if res.returncode == 77:
        print("SKIP: no Metal device")
    else:
        res.check_returncode()
