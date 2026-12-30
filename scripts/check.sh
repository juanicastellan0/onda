#!/usr/bin/env bash
set -euo pipefail
onda_repo=$(cd "$(dirname "$0")/.." && pwd)
cmake -S "$onda_repo" -B "$onda_repo/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$onda_repo/build" -j "${ONDA_JOBS:-2}"
G_DEBUG=fatal-warnings ctest --test-dir "$onda_repo/build" --output-on-failure
G_DEBUG=fatal-warnings xvfb-run -a "$onda_repo/build/onda_artefacts/Release/Onda" --waveform-tests "$onda_repo/build/test-artifacts/waveform"
python3 "$onda_repo/tests/test_install.py"
python3 "$onda_repo/tests/test_browser.py"
python3 "$onda_repo/tests/test_instance.py"
