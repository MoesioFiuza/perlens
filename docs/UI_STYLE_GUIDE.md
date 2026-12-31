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

Localidade ativa. Exemplos em pt-BR, com espaço entre número e unidade.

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

Use a localidade ativa (pt-BR na interface em português); contagens sem casas
decimais, razões de cobertura em percentual e FPS, não `1/s`, para taxas de
quadros. Use `—` para medida ausente e zero apenas para uma medida disponível.
Datas e durações devem seguir o mesmo padrão entre vistas.

## Hierarquia editorial obrigatória

1. **Estado operacional:** uma a três palavras, sempre que possível. Ex.:
   “Ao vivo”, “Gravando”, “Atualização pendente”, “Inconclusivo”.
2. **Contexto:** uma frase curta quando ajudar a decidir ou agir. Ex.:
   “Selecione duas sessões.”
3. **Detalhe técnico:** sob demanda ou na área de análise. Inclui schema,
   método estatístico, cobertura, limitações, motivo de indisponibilidade
   e identidade do stream. Não ocupa o cabeçalho operacional.
4. **Diagnóstico interno:** logs, documentação técnica e ferramentas de
   desenvolvimento. Sem caminhos internos, erros SQLite brutos, nomes de
   classes ou detalhes de protocolo na operação normal.

Use nomes de métricas consistentes: FPS médio, 1% Low, 0,1% Low,
Frametime P99, Hotspot da GPU, Potência da GPU, Utilização da CPU,
Pressão de memória, Eventos/min e Cobertura. Mude apenas a apresentação:
identificadores de Lua, exportações e mecanismos internos não mudam.

Remova subtítulos repetidos, textos promocionais e explicações defensivas.
Não preencha espaço vazio por obrigação. Use a cor de advertência para uma
restrição esperada e destaque falhas reais separadamente. Ao simplificar,
preserve origem, cobertura, incerteza, dados detectados/declarados,
resultados exatos/parciais e a diferença entre correlação e causalidade.

### Verificação antes da entrega

- Leia a tela na ordem de uso: estado, ação e resultado devem vir primeiro.
- Confira textos redundantes, acessibilidade, nomes, unidades e precisão.
- Verifique ausência de dados, espera, restrição e falha, além do caso normal.
- Confira temas claro e escuro, tamanho mínimo e escalas suportadas, sem
  reduzir fontes para encaixar textos.
- Preserve o Kaleidoscope, recortes angulares, superfícies opacas,
  Barlow Condensed, IBM Plex Mono e o vermelho do PerfLens.
- Compilar não é homologar. Registre o ambiente das verificações e as
  limitações da homologação visual.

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
