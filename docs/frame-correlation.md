# Correlação de frames — 0.7.3 / ciclo 07.4

Investigação **sob demanda** no Frame Trace. Correlação fora do processo instrumentado. A layer Vulkan não foi alterada.

## Reutilizado

- `correlate_aligned` / Pearson / Spearman (`src/core/temporal/Correlation.hpp`) — nesta investigação só desfasagem 0.
- `compute_stats` / percentis (`Statistics.hpp`).
- `CollectionScheduler` (mínimo 100 ms; perfil gráfico pede 250 ms).
- `SeriesHistory` e `metric_samples` (replay).
- Motor Lua: `ctx:frame_event` e `ctx:region` (nil no tick). Regra `frame.context` só em `evaluate_frame`.
- Eventos de frametime (`EventDetector`). Schema SQLite 3 inalterado.

## Alinhamento

Domínio canónico: nanossegundos de `CLOCK_MONOTONIC` / `steady_clock` (o receiver já recusa divergência). Relógio civil não entra.

Frametimes **não** são replicados por amostra de hardware. Cada amostra de telemetria agrega os intervalos cuja entrada cai na meia-resolução da série. Taxas (`*_per_s`) permanecem taxas de intervalo.

Sessões e identidades distintas não se misturam. PID+starttime só associa o produtor quando o processo do host confere; Proton/namespace fica como limitação.

## Perfil gráfico

Ativação explícita (Frame Trace → Configuração, ou paleta `collect.graphic`). Intervalo efetivo **250 ms**. Sensores e processos continuam a cada 2 ticks (~500 ms). Inventário de sensores ~30 s. Perfil normal restaura o intervalo gravado.

## Interface

Modo Investigar no Frame Trace (não é fragmento do Kaleidoscope). Janelas 1 / 3 / 5 / 10 s. Hipóteses com estados: consistentes, parciais, insuficientes, contraditórias. Sem causa obrigatória. Sem recomendações de sistema.

## Demo

`demo_bundle` / `attach_demo_metrics` no motor real. Cenários: GPU, CPU, armazenamento, RAM, VRAM, térmico, inconclusivo, contraditório, espúrio, resolução grosseira, perda, processo, namespace, posterior incompleto.

## Homologação pendente

- Jogos (sem anti-cheat) com captura nativa e perfil gráfico.
- Proton: PID do produtor vs host; herança de `VK_INSTANCE_LAYERS`.
- OptiScaler / Frame Generation: presents extra (ver `docs/compatibility/OPTISCALER.md`).

## Execução

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DPERFLENS_NATIVE_CAPTURE=ON
cmake --build build/debug --target perflens perflens_core_check perflens-frame-correlation-check
./build/debug/perflens-frame-correlation-check
./build/debug/perflens_core_check
./build/debug/perflens --demo --frame-trace
```

Overhead: `PERFLENS_FRAME_TRACE_PROFILE=A|B|C|D|E|F|G` com `--frame-trace-smoke` (C = captura + perfil gráfico, quando o perfil está gravado nas settings isoladas do teste).
