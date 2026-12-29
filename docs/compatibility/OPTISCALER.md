# Auditoria de compatibilidade — OptiScaler

Auditoria **somente leitura**. O PerfLens permanece independente: sem cópia de código, sem dependência, sem submódulo, sem compilação ou execução do OptiScaler, sem alteração da layer Vulkan, de jogos, Steam ou Proton.

**Referência lida:** `/home/Thomaschf/OptiScaler` (o caminho pedido `~/Referencias/OptiScaler` não existia nesta máquina). Revisão `43c528c9` (`2026-12-28`, mensagem *Allow custom Vulkan providers to specify which extensions they need*). Repositório declarado: [optiscaler/OptiScaler](https://github.com/optiscaler/OptiScaler).

**PerfLens comparado:** layer explícita `VK_LAYER_PERFLENS_frame_capture` (`src/vulkan_layer/Layer.cpp`, manifesto `manifest.json.in`), captura PLF1 documentada em `docs/native-frame-capture.md` e `docs/frame-ingestion-analytics.md`. HEAD local `1757a69`.

**Licenças:** OptiScaler núcleo GPLv3 (`LICENSE`); SDK de plugin MIT (`plugin_sdk/LICENSE`). Esta nota é documentação do PerfLens; não incorpora o OptiScaler.

Nada aqui foi homologado em jogo. Não se conclui incompatibilidade sem evidência. Uma chamada de apresentação **não** é, por si, um frame originalmente renderizado pelo jogo.

---

## Fatos comprovados (código)

### Natureza da interceptação

O OptiScaler **não** é uma Vulkan Implicit/Explicit Layer. Não há manifesto `VK_LAYER_*` próprio. É middleware Win32 (proxy DXGI/D3D/NGX e Microsoft Detours) que intercepta exportações de `vulkan-1` / `winevulkan`.

Evidência: `OptiScaler/hooks/Vulkan_Hooks.cpp`, `VulkanHooks::Hook` — `DetourAttach` em `vkCreateDevice`, `vkDestroyDevice`, `vkGetInstanceProcAddr`, `vkGetDeviceProcAddr`, `vkCreateInstance`, enumeração de dispositivos e superfície Win32. `HookDevice` anexa depois `vkQueuePresentKHR`, `vkCreateSwapchainKHR`, `vkDestroySwapchainKHR`, `vkGetSwapchainImagesKHR`, `vkAcquireNextImageKHR` / `2`, HDR e wait-for-present.

O PerfLens **é** layer explícita: `vkNegotiateLoaderLayerInterfaceVersion` (interface 2) em `Layer.cpp`; manifesto `type: GLOBAL` sem `implicit_layer`; ativação por `VK_INSTANCE_LAYERS` via `perflens-run`. Intercepta criação/destruição de instância, dispositivo e swapchain, filas e **somente** `vkQueuePresentKHR` no caminho de apresentação. Não injeta comandos nem sincronização gráfica.

São mecanismos distintos (Detours PE vs encadeamento do loader ELF). Isso **não** prova ausência de conflito; prova que não há duas layers Vulkan com o mesmo nome.

### Cadeia DXGI / Proton versus Vulkan nativo

Em jogos D3D sobre DXVK/vkd3d-proton, o OptiScaler trata o chamador DXGI (`dxgi.dll`, `d3d11.dll`, `d3d12.dll`, …) como *DXGI-backed*: o menu e a contagem de frames de jogo ficam na swapchain DXGI (`wrapped/wrapped_swapchain.cpp`, `LocalPresent` / `WrappedIDXGISwapChain4::Present`), não no `vkQueuePresentKHR` desse chamador. Comentários e ramos em `hkvkQueuePresentKHR` e `hkvkCreateSwapchainKHR` deixam o present Vulkan de DXVK passar ao original (`o_QueuePresentKHR`) com lógica de overlay/FG reduzida.

O PerfLens, se carregado no **loader nativo Linux**, observa o `vkQueuePresentKHR` que DXVK/vkd3d (ou o jogo Vulkan) emitem **depois** do thunk Wine → `libvulkan`. A camada DXGI do OptiScaler não publica esses eventos no protocolo PLF1.

Integração Wine/Proton no OptiScaler (código, não teste):

- `with_dx12/vkd3d_queue.cpp`: submissões na fila Vulkan do vkd3d-proton; `vkGetDeviceProcAddr` obtido de `winevulkan.dll`; comentário de que um loader “ao lado do jogo” não conhece esse dispositivo.
- `Vulkan_Hooks.cpp` `EnableRadvCooperativeMatrix2`: `__wine_set_unix_env` em `ntdll` (`radv_cooperative_matrix2_nv`).
- `IdentifyGpu.cpp` / `Spoofing.md`: detecção DXVK/vkd3d-proton e spoofing NVAPI sob Proton (`PROTON_FORCE_NVAPI`).
- Upscaler Vulkan-via-DX12: requisito documentado no código de Wine/Proton 11+ para texturas partilhadas.

### Hooks de apresentação e swapchains

**OptiScaler Vulkan** (`hkvkQueuePresentKHR`):

1. Presents da saída de Frame Generation (endereço de retorno `FromFGOutput` ou `IFGFeature_Vk::OwnsQueue`) vão a `FGOutputQueuePresent` → `o_QueuePresentKHR`.
2. Overlays / swapchains *pass-through* (`IsPassThroughPresent`) também chamam `o_QueuePresentKHR`.
3. Caso contrário: tempos de upscaler, overlay de menu (`MenuOverlayVk::QueuePresent`), `ExactSwapchain_Vk::Present`, e então ou `fg->QueuePresent` (swapchain de FG) ou `o_QueuePresentKHR`.
4. Pode devolver `VK_ERROR_OUT_OF_DATE_KHR` / `VK_SUBOPTIMAL_KHR` para forçar recriação (modo de present, FG subótimo).

**OptiScaler DXGI:** `DxgiFactoryWrappedCalls::CreateSwapChain*` envolve a swapchain; com FG, `FGHooks::CreateSwapChain*` pode criar uma swapchain extra. `Destroy`/`Resize` passam por wrappers e `Dx11wDx12Sync::PresentResizeMutex` em alguns caminhos XeFG.

**PerfLens:** `create_swap` / `create_shared_swaps` atribuem ID lógico novo a cada criação bem-sucedida; `destroy_swap` remove o ID; `present` envia um registro PLF1 por **chamada** `vkQueuePresentKHR` (até 8 alvos). Recriação com reutilização de handle Vulkan gera ID novo. Sem socket, encaminha sem captura.

### Frame Generation e upscaling

README do OptiScaler: substitui DLSS/FSR/XeSS em jogos que já os têm; **OptiFG é experimental e só DX12**. FG Vulkan nativo no código é substituição de FG já existente (FFX/Streamline/DLSSG Vulkan), não OptiFG.

Semântica interna Vulkan (não é API pública):

- `menu_common.h`: saídas FG Vulkan apresentam frames **gerados** à parte; os presents do jogo mostram os **reais**.
- `FGOutputQueuePresent`: “FG outputs present the real and the generated frames through this”.
- `hkvkQueuePresentKHR`: com `fgPresent`, incrementa `fgLastFrame`; `gameFrameRate.Present` **não** conta frames NGX no evaluate DLSSG; `GetInterpolatedFrameCount()` entra no *tick* de upscalers congelados.
- Comentário junto ao `FrameLimit`: a saída FG pode apresentar frames gerados a partir do present do jogo; limitar cada present Vulkan gerado atrasaria cada interpolado.
- Streamline: presents reais e gerados podem vir de **threads diferentes** (`menu_common.cpp`; `FromFGOutput` / módulo Streamline).
- Shaders `Reproject.h`: enumeração interna `FrameFake` / `FrameGenerated` — classificação de *reprojection*, não um bit no present Vulkan.

O PerfLens **não** distingue origem: cada `vkQueuePresentKHR` downstream é uma observação. FPS e intervalos são entre **inícios** dessas chamadas na mesma fila/swapchain (`docs/frame-ingestion-analytics.md`). Isso já está documentado independentemente do OptiScaler.

Upscaling: instâncias em `upscalers/`; tempos GPU lidos em `UpscalerInstances::ReadGpuTimesVk` no present Vulkan. Não altera o protocolo PerfLens.

### Sincronização e concorrência

- OptiScaler: mutexes (`_dxgiMutex`, `_passThroughSwapchainsMutex`, `_gameDevicesMutex`), `thread_local` para chamador DXGI e `_inFGCall`, `shared_lock` no present DXGI com XeFG, filas extra de FG (`IFGFeature_Vk::_extraQueues`), `DeferredRelease` após present não DXGI.
- PerfLens: snapshots imutáveis no dispatch; sem mutex no present; filas distintas podem publicar em paralelo; sequência/perda atómicas. A fila Vulkan exige sincronização externa (especificação), não imposta pela layer.

Não há evidência no código de um lock compartilhado entre os dois projetos (são processos/ABIs separados até o thunk).

### Destruição e recriação

OptiScaler `hkvkDestroySwapchainKHR`: esquece pass-through, overlay, ExactSwapchain, mapa DXGI; pode delegar a `fg->DestroySwapchain` e retornar sem `o_DestroySwapchainKHR`. `HookDevice` recusa segundo gancho se `o_CreateSwapchainKHR` já existe ou `vulkanSkipHooks`.

PerfLens remove entradas de swap/fila/dispositivo no destroy correspondente. Um handle reutilizado após destroy recebe ID novo na próxima create. Se o OptiScaler **não** destruir a swapchain real no driver quando o FG “possui” o handle, a layer ainda vê o destroy do handle que o jogo passou — o mapeamento interno FG é opaco para o PerfLens.

### Interfaces públicas para integração opcional

`plugin_sdk/optiscaler_plugin.h` (versão 3): `OptiPluginInit`, abas ImGui, INI `[Plugin.<name>]`, log, `ReInitUpscalers`, `RegisterProvider` (upscaler/FG FFX/DLSS). Restrição explícita: *draw callbacks must not call into D3D/Vulkan or present*.

**Não há** callback de present, etiqueta de frame gerado vs renderizado, nem exportação de `vkQueuePresentKHR`. Integrar o PerfLens como plugin ASI **não** fornece identidade de frames nem telemetria de apresentação. Usá-lo como `RegisterProvider` implicaria o PerfLens *ser* um upscaler/FG — fora de escopo e em tensão com GPLv3 se houvesse ligação.

Não existe API estável documentada para o PerfLens marcar frames gerados sem acoplamento interno ao OptiScaler.

---

## Riscos potenciais (mecanismo visível, efeito não medido)

1. **Multiplicidade de presents com FG.** Cada `o_QueuePresentKHR` / `fg->QueuePresent` que chegue ao loader nativo vira uma linha PLF1. Com FG Vulkan ativo, a taxa observada pelo PerfLens tende a incluir interpolados e, em overlays, presents que o próprio OptiScaler classifica como *não frames do jogo*. Interpretar isso como FPS do motor é um erro de produto, não necessariamente uma falha da layer.

2. **Ordem Detours × layer no mesmo `libvulkan`.** Em um processo que carregue **ambos** no mesmo loader (jogo Vulkan nativo Linux, ou Wine configurado para o mesmo `vkGetDeviceProcAddr` ELF), a ordem depende de quem anexa primeiro e de se `HookDevice` captura um ponteiro já *layered*. Possíveis efeitos: dupla instrumentação, OptiScaler a chamar a layer nas saídas FG, ou a layer a ver só o trampolim Detours. **Não observado em execução.** No Proton típico o Detours age no PE `winevulkan.dll` e a layer no ELF — ver hipóteses.

3. **Recriação forçada.** OptiScaler reescreve modos de present, `imageUsage`, e promove subótimo a *out of date*. O PerfLens trata cada create como nova série (ID de swapchain). Oscilação de recreate fragmenta séries e quebra continuidade (já definido: intervalo > 1 s, truncamento, falha).

4. **Filas extra de FG.** `OwnsQueue` desvia presents para `FGOutputQueuePresent`. O PerfLens cria IDs de fila em `vkGetDeviceQueue` / `2`. Filas criadas só pelo FG, se obtidas sem passar pelos hooks de `GetDeviceQueue` da layer, **não** entram no mapa e o present é encaminhado sem captura (`!stream`). Filas obtidas pelo jogo e reutilizadas pelo FG aparecem como a mesma série, misturando origens.

5. **Sobrecarga no present.** OptiScaler executa menu, cópias ExactSwapchain, HUD, Reflex, limite de FPS e leitura de timestamps de upscaler **dentro** do hook de present. A layer mede `enter_ns`/`return_ns` da chamada que **ela** vê. Se estiver *abaixo* do OptiScaler, mede sobretudo o driver; se *acima*, inclui trabalho do OptiScaler. Sem homologação de ordem, o “tempo na chamada” não é comparável entre sessões com e sem OptiScaler.

6. **Spoofing e extensões.** OptiScaler altera features/extensões/VRAM e pode empurrar `VK_LAYER_KHRONOS_validation` (`Vulkan_Spoofing.cpp`). Não referencia a layer PerfLens. Risco: create-device com cadeia de layers diferente da esperada pelo utilizador; não é conflito de nome.

7. **Licença.** Qualquer ligação ou inclusão do OptiScaler no PerfLens puxaria GPLv3. A via plugin MIT só cobre UI/INI/providers. Manter independência é também restrição legal, não só de produto.

8. **Anti-cheat / injeção.** Ambos injectam no processo gráfico (layer explícita vs Detours/DLL). Esta auditoria não avalia deteção. Política PerfLens: não habilitar em jogos com anti-cheat sem suporte do fornecedor.

---

## Hipóteses que exigem homologação

Estas afirmações são **plausíveis pelo código** e **não** foram verificadas (nenhum jogo, nenhum Proton, nenhum OptiScaler compilado):

| Hipótese | O que falta |
| --- | --- |
| Em Proton, Detours (PE) e layer PerfLens (ELF) encadeiam-se como jogo/DXVK → OptiScaler → winevulkan → `libvulkan` + layer → ICD, logo a layer vê presents **já** emitidos pelo OptiScaler/DXVK, inclusive FG e overlays. | Traço `VK_LOADER_DEBUG=layer` + log OptiScaler num título **sem** anti-cheat, autorizado, comparando `vkQueuePresentKHR` nativo com DXGI `Present`. |
| Com OptiFG (só DX12) + vkd3d-proton, o número de `vkQueuePresentKHR` nativos ≈ frames exibidos (reais + gerados), não frames do jogo. | Contagem lado a lado (DXGI Present vs PLF1) com FG on/off. |
| Sem FG, upscaler só (DLSS/FSR/XeSS), a taxa de `vkQueuePresentKHR` permanece 1:1 com o present do jogo. | Mesmo método; não assumir. |
| `perflens-run %command%` na Steam **não** instrumenta o `winevulkan` se o runtime não herdar `VK_INSTANCE_LAYERS` / caminho da layer no namespace do Proton. | Já assinalado em `docs/native-frame-capture.md`; o OptiScaler não muda esse facto. |
| Identificar frames gerados no PerfLens **sem** acoplar ao OptiScaler é inviável só com PLF1 atual (sem bit de origem, sem callback público). | Só avançar com protocolo próprio (ex. heurística de filas múltiplas) após medição, nunca copiando enums internos do OptiScaler. |
| Conflito de *inline hook* no mesmo `vkQueuePresentKHR` ELF (jogo Vulkan Linux + OptiScaler via Wine não aplicável, ou OptiScaler nativo futuro) pode quebrar uma das duas cadeias. | Só relevante se existir build Linux nativo do OptiScaler no mesmo loader; o código atual é Win32/Detours. |

---

## Independência do PerfLens

- Não adicionar OptiScaler ao grafo de build, a `third_party`, nem ao runtime.
- Não modificar `Layer.cpp` por este relatório: nenhum defeito da layer foi comprovado em execução conjunta.
- Telemetria continua a significar **chamada downstream de `vkQueuePresentKHR`**, não frame de jogo, não frame exibido, não frame gerado.
- Integração “opcional” futura, se existir, deve ser protocolo PerfLens ou UI de interpretação (avisar FG/upscaler quando o *utilizador* declarar a sessão), não plugin ASI nem Detours partilhados.
- Homologação, se autorizada, em títulos sem anti-cheat, sem alterar prefixos Proton globais, com rollback = não usar `perflens-run`.
