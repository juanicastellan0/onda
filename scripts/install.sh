#!/usr/bin/env bash
set -euo pipefail
onda_repo=$(cd "$(dirname "$0")/.." && pwd)
onda_build=true
onda_args=()
for onda_arg in "$@"; do
  case "$onda_arg" in
    --no-build) onda_build=false ;;
    --uninstall) onda_build=false; onda_args+=("$onda_arg") ;;
    --default|--no-default) onda_args+=("$onda_arg") ;;
    *) echo "Usage: $0 [--no-build] [--default|--no-default|--uninstall]" >&2; exit 2 ;;
  esac
done
if $onda_build; then
  cmake -S "$onda_repo" -B "$onda_repo/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build "$onda_repo/build" -j "${ONDA_JOBS:-2}"
  ctest --test-dir "$onda_repo/build" --output-on-failure
fi
python3 "$onda_repo/scripts/register.py" "${onda_args[@]}"
