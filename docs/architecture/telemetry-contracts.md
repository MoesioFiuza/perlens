# Contratos de telemetria

Tipos em `src/core/telemetry`. O núcleo não importa Qt.

## MetricStatus

`Available`, `Unavailable`, `Unsupported`, `PermissionDenied`, `Stale`, `Error`.

Se uma métrica exigir privilégios, o estado previsto é `PermissionDenied` com motivo textual.

## MetricSample

| Campo | Uso |
| --- | --- |
| `id` | Identificador estável (`cpu.utilization`) |
| `value` | NaN quando não disponível |
| `unit` | Unidade bruta (`%`, `B`, `B/s`) |
| `monotonic_ts` | `steady_clock` — intervalos e taxas |
| `wall_ts` | `system_clock` — apresentação |
| `source` | Origem (`collector.cpu`, `demo`) |
| `status` | `MetricStatus` |
| `unavailable_reason` | Texto quando não há valor |
| `freshness` | `Fresh`, `Reused` ou `Stale`. Reutilizar uma leitura preserva seu instante original. |

## Análise temporal

Só leituras novas, disponíveis e finitas entram nos cálculos. O diagnóstico ao vivo usa os últimos 60 s, independentemente da seleção e do cursor. O histórico em memória retém até 900 s, com limites de 9.001 pontos por série e 32 séries por armazenamento.

Cobertura é a duração dos intervalos contínuos dividida pela duração da janela. Na correlação, a frequência é dada em pares por segundo e o alinhamento é a fração de observações da série mais lenta que encontrou par. A tolerância não excede metade da cadência mediana da série mais rápida. Lacunas ou passos irregulares impedem a estimativa de defasagem.

## MetricDescriptor

Metadados de uma métrica (rótulo, unidade, grupo, intervalo nominal, se é taxa).

## HardwareDevice / HardwareTopology

Árvore genérica: `Machine`, `Package`, `Die`, `Ccd`, `Core`, `Thread`, `Cache`. Não assume dois CCDs nem 32 threads. A UI renderiza a árvore recebida.

## TelemetrySnapshot

Pacote atómico produzido por `ITelemetryProvider::collect()`: amostras, descritores, topologia, processos, armazenamento, rede, sensores, capacidades e estado da coleta.

## CollectorCapabilities

Identifica o provedor, se é demonstração, se é somente leitura, grupos implementados e não implementados.

## Provedores

- `UnavailableProvider` — estado `not-implemented`, valores `—`.
- `DemoProvider` — apenas com activação deliberada; `capabilities.demonstration == true`.

Coletores futuros devem implementar `ITelemetryProvider` sem conhecer QML.
