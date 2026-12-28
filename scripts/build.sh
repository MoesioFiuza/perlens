#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
preset="${1:-debug}"
cmake --preset "$preset"
cmake --build --preset "$preset"
echo "Binários em $root/build/$preset/"
