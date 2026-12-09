import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / "display-mode-select-test"
    subprocess.run(
        [
            "xcrun", "clang", "-O1", "-Wall", "-Wextra", "-Werror",
            "-I", str(root / "macos"),
            str(root / "tests/display_mode_select_test.c"),
            str(root / "macos/FNVDisplay.c"),
            "-lm",
            "-o", str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True, timeout=15)
