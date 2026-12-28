# Design system — Brutalismo Geométrico Simétrico

Tokens em `Theme.qml` (singleton). Nenhum valor cromático solto nas páginas.

## Paleta

Tema claro (predefinição) e tema escuro conforme a especificação do Ciclo 1. O destaque (`#C9242E` / `#E3454D`) é identidade, não o único sinal de erro. Erro usa `#215F5C` / `#7EC8C4` mais texto e losango de estado.

## Tipografia (OFL, empacotada)

| Papel | Família | Ficheiros |
| --- | --- | --- |
| Títulos | Barlow Condensed | `resources/fonts/BarlowCondensed-*.ttf` |
| Interface | Inter (variável) | `Inter-Variable.ttf` |
| Métricas | IBM Plex Mono | `IBMPlexMono-*.ttf` |

Licenças SIL OFL 1.1 em `resources/fonts/licenses/`. Sem carregamento remoto.

Escala: Display 56, página 40, métrica 44, secundário 20, corpo 15, meta 12. Números tabulares via IBM Plex Mono.

## Espaçamento e grelha

4 / 8 / 16 / 24 / 32 / 48 px. Grelha de 12 colunas. Recorte estrutural de 10 px. Ângulos 45° e 90°.

## Movimento

120–220 ms, expansão a partir do centro na troca de painel. `settings.reduceMotion` reduz a duração a 1 ms.

## Componentes

Ver `src/ui/components` e `src/ui/charts`. Gráficos de série usam `SparklineItem` no Qt Quick Scene Graph, sem Canvas contínuo.

## Marca

Símbolo original em `resources/icons/perflens.svg`: quatro cantos em rotação de 90°, cruz axial, losango central vermelho, contraste concreto/carvão. Nome `perflens.` Subtítulo `Linux Performance Instrumentation`.
