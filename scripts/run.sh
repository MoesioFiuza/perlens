#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
bin="$root/build/debug/perflens"
if [[ ! -x "$bin" ]]; then
  bin="$root/build/release/perflens"
fi
if [[ ! -x "$bin" ]]; then
  echo "Compile primeiro: cmake --preset debug && cmake --build --preset debug" >&2
  exit 1
fi
exec "$bin" "$@"
