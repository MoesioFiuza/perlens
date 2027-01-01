# Captura nativa de frames — 0.7.0 / ciclo 07.1

## Escopo e ambiente

No Fedora KDE Wayland x86-64 da auditoria, `vulkan-headers`, `vulkan-loader`,
`vulkan-loader-devel` e `vulkan-tools` eram 1.4.363. O loader também existe em
i686, mas os artefatos PerfLens são somente x86-64. `vkcube` e `vulkaninfo`
estavam disponíveis; não foram executados. Não houve instalação de pacotes,
alteração de arquivos do sistema ou execução de jogos. Sem headers, a opção
nativa não compila; no Fedora, o pacote necessário é `vulkan-headers`.

O caminho é Vulkan nativo: não depende do MangoHud, não captura OpenGL e não
requer Qt, Lua, SQLite ou link com o loader na biblioteca da layer. Steam
Runtime e Proton podem usar outros namespaces, bibliotecas e caminhos. DXVK
e VKD3D-Proton são candidatos por usarem Vulkan, mas isso não valida o
carregamento nem a semântica de apresentação nesses ambientes. Não há
compatibilidade verificada com eles, Flatpak, containers, 32 bits, GameMode,
OptiScaler ou jogos protegidos. Não tente habilitar em jogos com anti-cheat
sem suporte explícito do fornecedor.

## Execução local

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DPERFLENS_NATIVE_CAPTURE=ON
cmake -S . -B build/rel -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPERFLENS_NATIVE_CAPTURE=ON
cmake --build build/rel --target perflens perflens_frame_layer perflens-frame-receiver perflens-frame-check
```

Inicie `./build/rel/perflens-frame-receiver` em um terminal. Ele imprime
`PERFLENS_FRAME_SOCKET=/caminho/.../capture`. Em outro terminal, passe o endereço
ao processo escolhido. Exemplo **manual**, depois de autorizar o teste gráfico:

```sh
PERFLENS_FRAME_SOCKET='/caminho/impresso/capture' \
  ./build/rel/perflens-run /usr/bin/vkcube
```

Encerre primeiro a aplicação para receber a cauda dos datagramas e depois
pressione Ctrl+C no receiver para imprimir as estatísticas. Para comparar sem
instrumentação, execute `/usr/bin/vkcube` diretamente, sem `perflens-run`.
Em caso de falha do loader, acrescente `VK_LOADER_DEBUG=layer` apenas ao comando
instrumentado e procure a biblioteca e a layer `VK_LAYER_PERFLENS_frame_capture`
listadas como **Explicit**. A layer só é ativada no processo lançado e nos
descendentes que herdarem esse ambiente. Encerrar a aplicação e relançá-la
sem o wrapper é o rollback; não há daemon ou instalação para desfazer. Os
artefatos opcionais ficam no build e podem ser removidos dali.

Experimento futuro na Steam, somente manual: `PERFLENS_FRAME_SOCKET=/caminho/.../capture
/caminho/absoluto/build/rel/perflens-run %command%`. O wrapper preserva argumentos
e usa `exec`, incluindo com wrappers intermediários. Para o teste ser válido,
o runtime do jogo deve enxergar o manifesto, a biblioteca x86-64 e o socket
privado nos mesmos caminhos. Não foi testado sob Steam; remover a opção de
inicialização desativa o experimento.

## O que se mede

Uma observação representa uma chamada downstream de `vkQueuePresentKHR`, não
um frame exibido. São registrados início e retorno em nanossegundos do
`CLOCK_MONOTONIC`; a diferença é duração da chamada, não tempo de CPU, GPU,
latência de entrada ou tempo até a imagem aparecer. O intervalo de referência
é a diferença entre **inícios** de chamadas válidas de uma mesma fila e
swapchain. Não existe contagem global de frames somando alvos.

Uma chamada contém até oito alvos com swapchain, índice da imagem e resultado.
`pResults`, quando a aplicação o fornece, descreve cada swapchain mesmo se o
retorno agregado for erro. A layer copia `pResults[i]` sem o substituir pelo
agregado e devolve `rc` inalterado ao jogo. Sem `pResults`, um único alvo herda
o agregado; vários alvos só são conhecidos se o agregado for `VK_SUCCESS`.
`VK_SUBOPTIMAL_KHR` agregado com vários alvos e sem `pResults` é ambíguo. Um resultado subótimo agregado com vários alvos e sem `pResults`
também não permite inferir o estado de cada alvo. Recriar uma swapchain,
inclusive com reutilização do handle, produz um ID lógico novo.

O receptor identifica o produtor pelas credenciais Unix (`SCM_CREDENTIALS`):
UID, PID visível no namespace do receptor e `starttime` em `/proc/<pid>/stat`.
A layer declara o PID de `getpid()` no seu namespace; em Flatpak/Pressure Vessel
esse valor pode ser o NSpid interno, distinto do PID no host. A comparação
directa dos dois números rejeitava datagramas válidos. O receptor confirma o
PID declarado em `NSpid` de `/proc/<pid>/status` quando o ficheiro é legível;
a chave do stream é PID do host + `starttime`. Sem `NSpid`, a identidade
comercial não é inferida e o stream permanece associado só ao processo do
kernel. UID, `SO_PASSCRED` e o namespace de tempo continuam obrigatórios.
O autoteste compara o valor do `CLOCK_MONOTONIC` com duas leituras adjacentes
do `steady_clock` na máquina local; os testes entre processos verificam
timestamps e latências plausíveis no mesmo namespace de tempo. O tempo civil
não participa. O nome da aplicação vem de `/proc/PID/comm`, não de argumentos
ou da captura de conteúdo. `PERFLENS_APP_ID` é um claim do launcher, não
prova de ingestão: o executável Windows pode não herdar essa variável.

As estatísticas usam até os últimos 4.096 intervalos válidos de cada série.
FPS = `1e9 × N / soma(ns)`; média = `soma(ns) / N`. Percentis por
*nearest rank*, `ceil(p × N)`, posições começando em 1. P50 exige um
intervalo, P95 exige 20, P99 e 1% low exigem 100; abaixo do mínimo o campo
é omitido. 1% low = `1e9 / média(ns dos ceil(N/100) intervalos mais lentos)`,
não `1/P99`. Cobertura é a soma acumulada de intervalos válidos dividida
pelo tempo entre a primeira e a última observação da série; não estima
frames ausentes. Lacunas de sequência, tempo regressivo, intervalo superior
a 1 s, truncamento e falhas quebram a continuidade. Duplicatas e registros
atrasados não reescrevem o histórico.

## Dispatch, transporte e falhas

- `Layer.cpp`: negocia interface 2; encadeia `vkGetInstanceProcAddr`,
  `vkGetDeviceProcAddr` e resolução física; intercepta criação/destruição de
  instância, dispositivo e swapchain, `vkCreateSharedSwapchainsKHR`,
  `vkGetDeviceQueue`, `vkGetDeviceQueue2` e `vkQueuePresentKHR`. Não injeta
  comandos ou sincronização gráfica. O dispatch necessário é alocado na
  criação de instância/dispositivo; sem memória para encadear corretamente,
  devolve erro Vulkan em vez de prometer recuperação.
- Leituras de dispatch usam snapshots imutáveis e atomics sequencialmente
  consistentes; cópia e espera por leitores ficam na mutação de objetos, não
  na apresentação. A fila Vulkan já exige sincronização externa; filas
  diferentes podem publicar simultaneamente. As sequências e perdas por fila
  são contadores atômicos. Não há mutex, alocação por frame ou syscall de
  negociação no caminho de apresentação.
- `Protocol.hpp`/`Transport.hpp`: PLF1, little-endian, registro fixo de
  240 bytes, alinhamento de 8, com versão/tamanho, identidade do produtor,
  IDs lógicos, sequência, tempos, resultado, perdas acumuladas e alvos. O
  endereço privado e único delimita uma sessão de recepção. Um socket
  datagrama conectado por produtor usa `MSG_DONTWAIT | MSG_NOSIGNAL`.
  Sem arquivos por frame, TCP, memfd ou descritores passados entre processos.
- O receptor usa `SO_PASSCRED`, valida estrutura e credenciais do kernel e
  nunca interpreta datagramas como comandos. Diretório `0700`, socket `0600`.
  A fila do kernel limita datagramas; não há reserva ou garantia de equidade
  por produtor. Não se reporta uma ocupação instantânea que o transporte não
  mede. O receiver admite até 128 produtores, 128 filas e 128 séries por
  execução; mantém 256 registros por fila e 4.096 intervalos por série (até
  11,5 MiB de payloads nessas janelas, sem overhead das estruturas).
- Sem socket, a chamada é encaminhada sem captura. Em saturação descarta-se
  o registro novo e o produtor soma a perda; a próxima entrega informa o
  contador. Perdas na cauda não podem ser quantificadas se não houver uma
  próxima entrega. Se o receptor sair, erro permanente desativa captura no
  produtor; para reconectar, relance a aplicação. O receiver verifica
  encerramento do processo periodicamente, não interpreta uma janela parada
  ou minimizada como encerrada só por falta de presents. Diretórios são
  removidos na saída normal; após `SIGKILL`, pode restar um diretório privado
  vazio ou com socket inativo no runtime, removível depois de confirmar que
  o receptor terminou.

## Verificação sem renderização

```sh
./build/rel/perflens-frame-receiver --self-test
for fps in 30 60 120 144 165 240 360; do
  ./build/rel/perflens-frame-receiver --synthetic "$fps" || break
done
./build/rel/perflens-frame-check "$PWD/build/rel/native-capture/libperflens_frame_layer.so"
./build/rel/perflens-frame-check "$PWD/build/rel/native-capture/libperflens_frame_layer.so" --no-receiver
VK_LOADER_DEBUG=layer ./build/rel/perflens-run "$PWD/build/rel/perflens-frame-check" --loader
```

O check exercita a layer com um driver simulado (inclusive retorno de erro,
múltiplos alvos, recriação, saturação e desconexão); o modo loader carrega uma
instância Vulkan real, mas não cria janela, dispositivo gráfico ou swapchain.
O teste sintético é de transporte e análise, não mede impacto no FPS de um
jogo. A homologação funcional com `vkcube` está abaixo. A medição de impacto
em jogos ainda requer workloads equivalentes com e sem captura. Nenhum dado
é gravado pelo receiver ou associado a sessões Live neste ciclo.

Na rodada RelWithDebInfo, três segundos por taxa: 90, 180, 360, 432, 495,
720 e 1.080 registros recebidos respectivamente a 30, 60, 120, 144, 165, 240
e 360/s, sem perdas. CPU do receptor: 0,10–0,44% de um núcleo; pico de RSS:
4.184–4.368 KiB. P99 de ingestão: 22,45–36,13 µs. A publicação sintética
teve P99 de 7,03–13,18 µs (não ficou abaixo de 10 µs em todas as taxas).
Na cadeia mock, o P99 do hook foi 2,53 µs ativo e 0,04 µs sem receptor;
o da publicação amostrada foi 1,98 µs. A saturação provocada rejeitou
1.881 de 2.048 envios não bloqueantes. Esses números são de uma rodada
local, não limites garantidos nem medições de uma aplicação gráfica.

## Homologação gráfica — Fedora KDE Wayland

Testado com o RelWithDebInfo 0.7.0 e `/usr/bin/vkcube`, Wayland nativo, janela
solicitada de 480×320, `VK_PRESENT_MODE_FIFO_KHR` (`--present_mode 2`), monitor
a 155 Hz e RX 9070 (RADV 26.3.2, Vulkan 1.4.363). Houve um aviso do RADV sobre
conformidade igualmente no baseline e com a layer. Nenhuma execução retornou
erro.

Comandos equivalentes aos executados, com o ambiente da sessão Wayland
e as variáveis definidas apenas para cada processo:

```sh
# A: sem layer
/usr/bin/vkcube --wsi wayland --present_mode 2 --width 480 --height 320 --c 240 --suppress_popups
# B: layer explícita, sem receiver; VK_LOADER_DEBUG=layer também foi usado em uma rodada curta
env -u PERFLENS_FRAME_SOCKET ./build/rel/perflens-run /usr/bin/vkcube \
  --wsi wayland --present_mode 2 --width 480 --height 320 --c 240 --suppress_popups
# C: iniciar primeiro ./build/rel/perflens-frame-receiver em outro terminal
PERFLENS_FRAME_SOCKET='/caminho/impresso/capture' ./build/rel/perflens-run /usr/bin/vkcube \
  --wsi wayland --present_mode 2 --width 480 --height 320 --c 240 --suppress_popups
```

Três rodadas na ordem ABC, BCA e CAB; CPU = tempo de usuário + sistema dividido
pelo tempo de execução, com RSS/PSS amostrados via `smaps_rollup` após 450 ms.
Medianas das três rodadas, CPU como % de um núcleo e memória em KiB:

- A: 4,71%; RSS/PSS 42.236/12.359; 1,587 s.
- B: 4,90%; RSS/PSS 42.216/12.400; 1,586 s.
- C: 4,91%; RSS/PSS 42.184/12.388; 1,586 s.
- Receptor em C: 0,27–0,28% de CPU; RSS/PSS 4.396/379 KiB em uma rodada
  complementar com 21 amostras.

O loader registrou a biblioteca PerfLens nas cadeias reais de criação de
instância e dispositivo. Nos três testes C da comparação, o receptor
confirmou o PID e o início do `vkcube`, uma fila e dois IDs de swapchain
(4 e 236 apresentações). Foram 720 registros reais, sem lacunas, duplicatas,
erros de apresentação ou rejeições. Não houve intervalos entre as duas
swapchains. Na série de 236 apresentações: FPS 154,53–154,61; média
6,468–6,471 ms; P50 6,452–6,453 ms; P95 6,519–6,550 ms; P99
6,839–6,895 ms; 1% low 78,34–79,59 FPS. Publicação amostrada: P99
4,54–5,81 µs; ingestão: P99 24,15–32,04 µs. A fila Unix tem limite de
512 datagramas enfileirados no sistema testado; ocupação instantânea não
foi medida. FIFO a 155 Hz e ausência de uma série por frame nos cenários A/B
impedem concluir impacto percentual no FPS ou no P99 em carga real.

Para desconexão, o mesmo comando C usou `--c 720`. O primeiro receptor
foi encerrado com SIGINT após ~1,3 s (206 registros); um segundo receptor
iniciou em novo socket e não recebeu registros do processo já aberto.
O `vkcube` terminou as 720 apresentações em 4,692 s, com código 0 e a mesma
mediana de RSS/PSS antes e depois (42.140/12.350 KiB). Em seguida, um
relançamento instrumentado entregou 120/120 registros; o relançamento
sem wrapper também encerrou normalmente. Os diretórios IPC dos testes
foram removidos. Não houve instalação global, alteração permanente ou
escrita no banco Live.

O caminho de publicação usa um envio não bloqueante por observação, sem
retry. Falhas como `EAGAIN` e `ENOBUFS` incrementam a perda, e falhas de
desconexão desabilitam publicações futuras. O fechamento real foi exercitado;
`ENOBUFS` não foi induzido nesta etapa. A revisão não encontrou comandos ou
esperas adicionais de GPU nem mutex de aplicação no hook de apresentação;
as mutações de objetos podem aguardar leitores dos snapshots de dispatch
fora desse hook. O `vkcube` não exercitou múltiplas filas concorrentes,
resultados individuais mistos ou falhas do driver; não se estende a esses
casos a homologação gráfica.

Redimensionamento, minimização e restauração não foram acionados
manualmente. Para validar, rode C com `--c 1800`, redimensione a janela pelas
bordas, minimize por alguns segundos, restaure e feche normalmente. Depois
encerre o receptor com Ctrl+C: verifique que IDs de swapchain novos têm
séries independentes e que uma pausa longa não vira frametime contínuo.
