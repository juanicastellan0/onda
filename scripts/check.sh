#!/usr/bin/env bash
set -euo pipefail
onda_repo=$(cd "$(dirname "$0")/.." && pwd)
cmake -S "$onda_repo" -B "$onda_repo/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$onda_repo/build" -j "${ONDA_JOBS:-2}"
G_DEBUG=fatal-warnings ctest --test-dir "$onda_repo/build" --output-on-failure
G_DEBUG=fatal-warnings xvfb-run -a "$onda_repo/build/onda_artefacts/Release/Onda" --waveform-tests "$onda_repo/build/test-artifacts/waveform"
for onda_test in install browser instance session video keys; do
  python3 "$onda_repo/tests/test_$onda_test.py"
done
