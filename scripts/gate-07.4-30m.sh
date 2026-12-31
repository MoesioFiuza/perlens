#!/usr/bin/env bash
# Sessão sintética isolada de 30 min. Sem jogos. Sem sudo. XDG privado.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
bin="${PERFLENS_BIN:-$root/build/relwithdebinfo/perflens}"
rx="${PERFLENS_RECEIVER:-$root/build/relwithdebinfo/perflens-frame-receiver}"
if [[ ! -x "$bin" || ! -x "$rx" ]]; then
  echo "Compile: cmake --preset relwithdebinfo -DPERFLENS_NATIVE_CAPTURE=ON && cmake --build --preset relwithdebinfo" >&2
  exit 1
fi
dir="$(mktemp -d "$root/build/gate-07.4-XXXXXX")"
export XDG_RUNTIME_DIR="$dir/run"
export XDG_CONFIG_HOME="$dir/config"
export XDG_DATA_HOME="$dir/data"
export XDG_CACHE_HOME="$dir/cache"
export XDG_STATE_HOME="$dir/state"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
chmod 700 "$XDG_RUNTIME_DIR"
log="$dir/app.log"
echo "dir=$dir"
QT_QPA_PLATFORM=offscreen PERFLENS_FRAME_CAPTURE=1 PERFLENS_FRAME_TRACE_PROFILE=H \
  "$bin" --frame-trace-smoke --overhead 1830 >"$log" 2>&1 &
app_pid=$!
socket=""
for _ in $(seq 1 40); do
  if socket=$(grep -o 'PERFLENS_FRAME_SOCKET=.*' "$log" 2>/dev/null | tail -1 | cut -d= -f2-); then
    [[ -n "$socket" ]] && break
  fi
  sleep 0.25
done
if [[ -z "$socket" ]]; then
  echo "Socket de ingestão não apareceu." >&2
  kill "$app_pid" 2>/dev/null || true
  exit 1
fi
echo "socket=$socket"
PERFLENS_FRAME_SOCKET="$socket" "$rx" --produce 60 1800 | tee "$dir/produce.log"
wait "$app_pid"
echo "log=$log"
grep -E 'overhead|isolation|PROFILE' "$log" | head -5
grep overhead "$log" | tail -3
echo "db=$(find "$XDG_DATA_HOME" -name 'sessions.sqlite' -printf '%s' 2>/dev/null || true)"
ls -l "$XDG_DATA_HOME"/perflens/live 2>/dev/null || true
