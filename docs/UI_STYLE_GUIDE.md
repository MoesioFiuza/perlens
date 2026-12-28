# Linguagem de interface — PerfLens

Referência permanente. A interface informa o que ocorre, o valor, a unidade, o estado e a ação. Não descreve a implementação.

## Princípios

- Frase curta, técnica e direta.
- Um fato por linha visível.
- Sem adjetivos, promoção ou subtítulo que repita o título.
- Sem nomes de classes, arquivos, protocolos ou variáveis de ambiente na vista principal.
- Indisponível é "—", nunca zero inventado.

## Níveis

1. Principal: nome, valor, unidade, estado, ação, evento, erro operacional.
2. Tooltip, inspetor ou expansão: fórmula, origem, limite, evidência, identidade completa.
3. Documentação: arquitetura, IPC, SQLite, variáveis de ambiente, concorrência.

## Vocabulário

Manter: FPS, Frametime, Frame Trace, Lua Studio, CPU, GPU, VRAM, Swapchain, Stream, Replay, P95, P99, IOPS, PSI, IPC.

Distinguir: captura, coleta, gravação, sessão, reprodução, aplicação, evento, diagnóstico, disponibilidade, descontinuidade, perda.

Estados de sessão: Live, Demo, Reprodução. Não misturar Demo e Live.

## Capitalização

- Títulos de ferramenta e página: Title Case técnico (Frame Trace, Lua Studio) ou nome próprio da vista (Processador).
- Botões e ações: primeira maiúscula, sem ponto final (Gravar, Preparar captura).
- Estados: primeira maiúscula (Captura desativada, Interrompida).

## Números e unidades

Localidade pt_BR. Espaço entre número e unidade.

| Grandeza     | Exemplo   | Precisão visual      |
|--------------|-----------|----------------------|
| Temperatura  | 52 °C     | 1 decimal            |
| Frequência   | 4,2 GHz   | 1–2 decimais em GHz  |
| Potência     | 145 W     | 1 decimal            |
| Memória      | 8,4 GiB   | 1 decimal            |
| FPS          | 120 FPS   | inteiro ou 1 decimal |
| Frametime    | 6,94 ms   | 2 decimais           |
| Percentual   | 12,4 %    | 1 decimal            |

A formatação não altera o valor armazenado.

## Vazios

Título direto. Uma ação principal. Descrição só se for necessária para agir.

Adequado: `Captura desativada` + Preparar captura.

Inadequado: parágrafo sobre o receiver, a layer ou o motor de análise.

## Erros

O que falhou, o motivo conhecido, a ação. Sem causa não verificada. Detalhe técnico copiável ou expansível.

## Tooltips

Uma ou duas frases. Semântica, não tutorial. O gráfico de frametime deve esclarecer que o intervalo é entre entradas de `vkQueuePresentKHR`, não tempo de GPU nem de exibição.

## Adequado / inadequado

| Adequado                    | Inadequado |
|-----------------------------|------------|
| Demonstração · Interrompida | Demo determinística · sessão interrompida |
| Acompanhar                  | Seguir Demo |
| Sucesso                     | Resultado 0 |
| Duração da apresentação     | vkQueuePresentKHR como rótulo principal |
| Intervalo selecionado       | Escopo · Intervalo selecionado |
