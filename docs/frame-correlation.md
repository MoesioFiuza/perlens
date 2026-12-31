# Correlação de frames — 0.7.3 / ciclo 07.4 (encerramento)

Investigação sob demanda no Frame Trace. Correlação fora do processo instrumentado. A layer Vulkan não foi alterada. Continuação: ciclo 07.5 (comparação de frames) em `docs/frame-comparison.md`.

## Cadências

Anteriormente o perfil gráfico só encurtava o scheduler para 250 ms; sensores e processos corriam a cada 2 ticks (~500 ms) e RAM/VRAM iam no mesmo tick da GPU.

| Grupo | Antes (gráfico) | Final (gráfico) | Normal |
| --- | --- | --- | --- |
| CPU / GPU util. / armazenamento | ~250 ms | 250 ms | 1000 ms |
| RAM / VRAM | ~250 ms | 500 ms | 1000 ms |
| Rede | ~250 ms | 1000 ms | 1000 ms |
| Sensores / térmico GPU | ~500 ms | 1000 ms | 2000 ms |
| Processos | ~500 ms | 2000 ms | 2000 ms |
| Inventário hwmon | 30 s | 30 s | 30 s |
| Política CPU / PCIe | 5 s / 10 s | 5 s / 10 s | 5 s / 10 s |

Amostras fora de período ficam `Reused` (timestamp de origem preservado). `ingestible()` exige `Available+Fresh`.

## Domínio temporal

`src/core/time/MonotonicClock.hpp`: nanossegundos de `CLOCK_MONOTONIC`. Sandwich com `steady_clock::now()` (glibc = mesma época). Unidades ns. Precisão: relógio do kernel, não civil.

- Origem da captura: `clock_gettime(CLOCK_MONOTONIC)` na layer (inalterada).
- Ingestão: `steady_clock` no receiver; recusa se o sandwich falhar.
- Origem da sessão: primeiro tick persistido (`origin_ns_`).
- Pausa/retoma: o relógio não pára; há lacuna de amostras, não rebobinagem.
- Replay: timestamps gravados; não se cria época nova.

## Correlação com defasagem

Pearson e Spearman reportam-se sempre a defasagem 0 após alinhamento à resolução efetiva (sem reutilizar o mesmo ponto de hardware). Varredura limitada (±3 passos, mínimo 12 pares, variância não nula). Autocorrelação > 0,85: não varre. Uma defasagem só é anotada se for **única** e material (|r| ≥ 0,55 e +0,20 vs lag 0). Vários hits → inconclusivo, não se escolhe o maior |r|. Não é causalidade.

## Hipóteses

Cada hipótese tem critérios, evidências a favor/contra e indisponibilidade. Não se afirma: GPU busy = gargalo; VRAM = paging; temperatura = throttling; CPU+disco = shaders; cadência = VSync; perda de captura = stuttering.

## Execução

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DPERFLENS_NATIVE_CAPTURE=ON
cmake --build build/debug --target perflens perflens_core_check perflens-frame-correlation-check
./build/debug/perflens-frame-correlation-check
./build/debug/perflens_core_check
cmake --preset relwithdebinfo -DPERFLENS_NATIVE_CAPTURE=ON
cmake --build --preset relwithdebinfo
./build/debug/perflens --demo --frame-trace
```

Directório canónico RelWithDebInfo: `build/relwithdebinfo` (ver `docs/BUILD.md`). `build/rel` permanece como árvore anterior.

O target `perflens` constrói `perflens-lua-worker` no mesmo directório. Sem o worker, o Qt reporta `isolation=0` / `binário inacessível`.

Overhead isolado (sem jogos): `scripts/overhead-07.4.sh` — perfis A–G com `XDG_*` privado e `QT_QPA_PLATFORM=offscreen`. Não declara impacto em FPS real.

Homologação manual: jogo sem anti-cheat, perfil gráfico, captura nativa, investigar um evento, confirmar cadências na instrumentação (`*` = intervalo), Proton PID+starttime, OptiScaler/FG como presents extra.
