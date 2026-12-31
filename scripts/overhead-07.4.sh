#!/usr/bin/env bash
# Overhead sintético isolado do ciclo 07.4. Sem jogos comerciais. Sem sudo.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
bin="${PERFLENS_BIN:-$root/build/relwithdebinfo/perflens}"
if [[ ! -x "$bin" ]]; then
  bin="$root/build/debug/perflens"
fi
if [[ ! -x "$bin" ]]; then
  echo "Compile perflens (Debug ou RelWithDebInfo) primeiro." >&2
  exit 1
fi

run_mode() {
  local mode="$1"
  local dir
  dir="$(mktemp -d /tmp/perflens-oh-XXXXXX)"
  export XDG_RUNTIME_DIR="$dir/run"
  export XDG_CONFIG_HOME="$dir/config"
  export XDG_DATA_HOME="$dir/data"
  export XDG_CACHE_HOME="$dir/cache"
  export XDG_STATE_HOME="$dir/state"
  mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
  chmod 700 "$XDG_RUNTIME_DIR"
  echo "===== perfil $mode dir=$dir ====="
  QT_QPA_PLATFORM=offscreen PERFLENS_FRAME_TRACE_PROFILE="$mode" \
    "$bin" --frame-trace-smoke --overhead 10 2>&1 | tee "$dir/overhead.log" || true
}

for mode in A B C D E F G; do
  run_mode "$mode"
done
echo "Overhead 07.4: cargas sintéticas. Não interpretar como FPS de jogo."
