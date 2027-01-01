# Contrato semântico das métricas — Ciclo 08-A

Motor único: `frames::summarize` em `src/frames/Analytics.hpp` (quantis ao vivo e recortes) e `frames::exact_summarize` em `src/frames/ExactAnalytics.hpp` (replay completo). Biblioteca, Frame Trace e Performance Comparison não implementam fórmulas paralelas: consomem esse motor após `load_frame_side` / `Registry`.

Observação: chamada downstream a `vkQueuePresentKHR` na mesma fila e swapchain. Não é frame renderizado, frame gerado, frame exibido, tempo de GPU nem latência de entrada.

Intervalo válido: diferença positiva de `CLOCK_MONOTONIC` entre **entradas** consecutivas, na mesma época de gravação, sem perda de sequência, sem regressão de relógio, sem falha Vulkan no alvo, sem troca de swapchain (quando o fluxo não filtra um alvo) e com Δt ≤ 1 s.

N = número de intervalos válidos. Ausência de valor (N insuficiente ou recorte vazio) não é zero.

## Fórmulas

| Métrica | Unidade | Fórmula | Validade |
|---|---|---|---|
| Frametime médio | ms | ΣΔt / N | N ≥ 1 |
| FPS médio | FPS | N / ΣΔt = 1000 / média(ms) | N ≥ 1, média > 0 |
| FPS por janela | FPS | apresentações na faixa / duração da faixa | faixa sem descontinuidade; N da faixa via `series_n`, não vértices min/max |
| Mediana | ms | média dos dois centrais se N par | N ≥ 1 |
| Percentil Pp | ms | nearest-rank: índice `ceil(N × p/1000) − 1` em ns ordenados (`(N×p + 999)/1000 − 1` com p em milésimos) | P95: N ≥ 20; P99: N ≥ 100; P99,9: N ≥ 1 000 |
| 1% Low | FPS | `count / Σ(ceil(N/100) maiores Δt)` | N ≥ 100. Não é 1/P99 |
| 0,1% Low | FPS | idem com `ceil(N/1000)` | N ≥ 1 000. Não é 1/P99,9 |
| Desvio | ms | raiz da variância populacional Welford (÷ N, não N−1) | N ≥ 1 |
| MAD | ms | mediana \|Δt − mediana\| | N ≥ 1 |
| Eventos de frametime | contagem | pico / sequência lenta / degradação sustentada do `EventDetector` | não inclui gap, perda, inativo, retomada |
| Eventos/min | 1/min | 60 × (picos + sequências + sustentados) / ΣΔt válidos | ΣΔt > 0 |
| Intervalos na meta | % | N(Δt ≤ 1/f) / N | f > 0, distribuição presente |
| Tempo na meta | % | ΣΔt(Δt ≤ 1/f) / ΣΔt | f > 0 |
| Tempo acima do limiar | s | ΣΔt(Δt > limiar) | limiares 16,67 / 25 / 33,33 ms são convencionais; a meta usa 1/f exacto |
| Cobertura temporal | [0,1] | ΣΔt válidos / extensão do recorte no relógio da gravação | recorte com origem; N ≥ 1. Sem origem alinhada, ausente |
| Cobertura da captura | [0,1] | chamadas aceites / (aceites + perdas observáveis + excluídas) | sem truncamento; um alvo. Não estima o que ocorreu fora do recorte |
| Perdas | contagem | `max(salto de sequência da fila, Δdropped do produtor)` por época | não inventa frametimes |

Método de resumo da Biblioteca: `present-intervals/3` (cobertura temporal a partir de `side.temporal_coverage`). Método da comparação: `performance-comparison/3`. Cache de resumo inválida-se pela chave de método, sem migração SQLite.

## Frame Generation

A layer observa Present. Não distingue frames gerados dos renderizados. OptiScaler, DLSS, FSR ou bibliotecas relacionadas não inferem FG. Campo `declared.fg` é declaração do utilizador. Com FG declarado, a origem das apresentações é indeterminada; não se divide o FPS pelo multiplicador.
