import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
host = root / "upstream/recomp/host"

targets = [
    ("fnv", []),
    ("fallout3", ["-DFNV_GAME_FALLOUT3"]),
    ("oblivion", ["-DFNV_GAME_OBLIVION"]),
    ("skyrim", ["-DFNV_GAME_SKYRIM"]),
]

with tempfile.TemporaryDirectory(prefix="fnv-scene-sun-") as temp:
    for name, defines in targets:
        binary = Path(temp) / f"scene-sun-{name}"
        subprocess.run(
            [
                "xcrun", "clang", "-O1", "-Wall", "-Wextra", "-Werror",
                *defines,
                "-I", str(host),
                "-I", str(root / "upstream/recomp"),
                str(root / "tests/scene_sun_test.c"),
                str(host / "scene_camera.c"),
                "-lm",
                "-o", str(binary),
            ],
            check=True,
        )
        subprocess.run([str(binary), "direct"], check=True, timeout=15)
        subprocess.run([str(binary), "tes"], check=True, timeout=15)
        print(f"PASS {name} (direct + TES->Sky)")
