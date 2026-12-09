#!/usr/bin/env bash
# Run with bash from WSL. Keep all game-derived artifacts outside the repo.
set -euo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
GEN="${1:-/mnt/c/SkyrimNativeRecompiled/generated_simd}"
EXE="${2:-/mnt/c/SkyrimImport/TESV.exe}"
OUT="${3:-$HOME/skyrim-native-arm64-linux}"
JOBS="${SKYRIM_JOBS:-2}"
if [[ ! -f "$GEN/emit_report.json" || ! -f "$EXE" ]]; then
  echo "Missing generated files or TESV.exe; check the paths." >&2
  exit 1
fi
if ! command -v python3 >/dev/null || ! command -v aarch64-linux-gnu-gcc >/dev/null || ! command -v aarch64-linux-gnu-ld >/dev/null || ! dpkg -s libc6-dev-arm64-cross >/dev/null 2>&1; then
  echo "Installing Ubuntu ARM64 Linux cross-compiler (sudo may request your password)."
  sudo apt-get update
  sudo apt-get install -y python3 gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu libc6-dev-arm64-cross
fi
python3 -B "$ROOT/ios/compile_arm64_linux.py" --generated "$GEN" --exe "$EXE" --out "$OUT" --jobs "$JOBS"
