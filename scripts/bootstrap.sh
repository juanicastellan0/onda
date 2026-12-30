#!/usr/bin/env bash
# Obtain development headers without sudo; runtime libraries stay system-managed.
set -euo pipefail
onda_repo=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$onda_repo/.deps/packages"
cd "$onda_repo/.deps/packages"
apt-get download libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libglib2.0-dev
for onda_package in ./*.deb; do
  dpkg-deb -x "$onda_package" "$onda_repo/.deps"
done
echo "SDK ready. Build: cmake -S $onda_repo -B $onda_repo/build -G Ninja -DCMAKE_BUILD_TYPE=Release"
