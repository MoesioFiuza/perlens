# Arquitetura — Ciclo 1

PerfLens separa coleta, representação, agendamento, histórico, ponte C++/QML e apresentação.

```text
coletores  →  ITelemetryProvider  →  CollectionScheduler (thread própria)
                                          ↓
                                   SeriesHistory (buffer circular)
                                          ↓
                               TelemetryController (fila para a UI)
                                          ↓
                                      QML / Scene Graph
```

## Módulos implementados

| Módulo | Função | Dependência de GUI |
| --- | --- | --- |
| `src/core/telemetry` | Contratos: amostra, descritor, estado, topologia, snapshot | Não |
| `src/core/history` | Buffer circular por série | Não |
| `src/core/scheduler` | Intervalo, pausa, thread de coleta | Não |
| `src/collectors` | `UnavailableProvider` (predefinição) e `DemoProvider` (`--demo`) | Não |
| `src/platform/linux` | Identidade da sessão (`os-release`, hostname, XDG) em leitura | Não |
| `src/ui` | Tema, geometria, páginas, `SparklineItem` (QSG) | Sim (Qt 6) |
| `src/scripting` | Ponto de extensão para Lua 5.4 | — |

O núcleo (`perflens_core`) compila sem Qt. A aplicação gráfica liga-se a esse núcleo.

## Fluxo da aplicação

1. `main` recusa `euid == 0`.
2. Estilo Qt Quick Controls: `Basic` (sem Kirigami, sem estilo de plataforma como identidade).
3. `--demo` ou `PERFLENS_DEMO=1` selecciona o provedor de demonstração de forma explícita.
4. Sem essa opção, o provedor devolve `Unavailable` com motivo; não há fallback silencioso para dados sintéticos.
5. A coleta em segundo plano está ligada por omissão: janela inactiva não pausa os coletores. Pausa explícita no cabeçalho. Sem daemon.
6. Preferências (tema, movimento reduzido, intervalo) gravam-se em XDG (`QSettings` Ini, organização `perflens`).

## Pontos de extensão (não ligados neste ciclo)

- Coletores `procfs` / `sysfs` / `hwmon`.
- Scripts Lua de terceiros (apenas regras internas no Ciclo 5).
- SQLite para histórico persistente.
- libdrm para GPU.

## Limitações deste ciclo

- Sem coletores reais de hardware.
- Histórico apenas em memória, 180 amostras por série.
- Inventário de hardware limitado à identidade da sessão e, em `--demo`, a dispositivos rotulados como sintéticos.
