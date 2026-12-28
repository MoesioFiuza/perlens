# PerfLens Geometry

Biblioteca interna: tokens em `GeometryTokens.qml` e componentes em `src/ui/components`.

## Famílias

| Família | Uso neste ciclo |
| --- | --- |
| Cruciforme | Instrumento central da visão geral (quatro quadrantes, eixos) |
| Concêntrica | Painel GPU (`ConcentricIndicator`, polígonos aninhados) |
| Radial | Sensores (`RadialIndicator`) |
| Axial | Navegação, rodapé, gráficos bidireccionais (leitura/escrita, rx/tx) |
| Modular | Núcleos, blocos de memória, matriz de sensores |
| Diametral | Marca, recortes de moldura, losangos de estado |

A simetria organiza o quadro, não os dados. Séries temporais nunca são espelhadas. Hardware assimétrico cabe numa composição equilibrada (`CoreTopologyGrid` segue a árvore real).

## Regras

- Não inventar componentes de hardware.
- Não duplicar métricas para preencher vazios.
- Indisponível mostra `—` e o motivo.
- Recortes rectos, sem vidro, néon, sombra ou cartões redondos.
