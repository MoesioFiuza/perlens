# Coletores Linux — 0.7.5

Os coletores consultam procfs e sysfs somente para leitura, sem comandos externos.

## Agendamento

O `CollectionScheduler` mantém o intervalo do perfil (1000 ms normal, 250 ms gráfico).
`set_graphic_profile` publica apenas um pedido atômico; `graphic_profile()` consulta
esse pedido. A thread coletora lê o pedido uma vez no início de `collect()` e é a
única a alterar o perfil aplicado, os relógios e os caches. Mudar o perfil não
reinicia os prazos de PSS, threads, processos, política de CPU ou PCIe.

O agendamento compara o início de cada ciclo com o anterior **daquele grupo**
(tolerância de 20 ms). A observação usa os relógios monotônico e civil do início
da leitura do grupo. O timestamp global do snapshot indica o **fim** da coleta.
`CollectorTiming` registra os horários da observação e as falhas apuradas após a
leitura, sem acumular falhas de outros grupos. Em um intervalo sem leitura,
`ran=false`, duração e falhas são zero e os horários originais são mantidos.
As métricas `Reused` preservam valor, estado e horários; não entram novamente no
histórico. As listas de dispositivos, interfaces, sensores e processos também
continuam disponíveis entre leituras.

| Grupo | Perfil normal | Perfil gráfico |
| --- | --- | --- |
| CPU, GPU (utilização), armazenamento | 1000 ms | 250 ms |
| RAM, VRAM/GTT | 1000 ms | 500 ms |
| Rede, política de CPU | 1000 ms / 5 s | 1000 ms / 5 s (sem aumento) |
| Ligação PCIe | 10 s | 10 s |
| Sensores hwmon e térmico da GPU | 2000 ms | 1000 ms |
| Processos | 2000 ms | 2000 ms |
| CPU, RSS e escrita do PerfLens; tempo de atividade | 1000 ms | 250 ms |
| CPU por thread do PerfLens (`self.threads`) | 2 s | 2 s |
| PSS do PerfLens (`self.pss`) | 5 s | 5 s |
| Inventário de hardware, sensores e nome do host | 30 s | 30 s |

Os períodos são nominais: a atualização ocorre na primeira execução elegível.
O inventário inclui a topologia da CPU, caminhos de energia e temperatura,
DRM, zram, classificação de rede, discos, montagens e capacidade dos sistemas
de arquivos. Mudanças podem demorar até a próxima descoberta para aparecer.
Os contadores de I/O continuam na cadência rápida. A política de CPU inclui
o inventário de cache L1–L3. O grupo `inventory` mede o nome do host; cada
coletor contabiliza sua própria descoberta.

`/proc/self/task` e `/proc/self/smaps_rollup` têm agendamentos independentes.
A CPU de uma thread exige duas leituras da mesma identidade TID + início e usa
o intervalo real entre elas. A taxa de escrita também tem referência própria.
Quando uma nova leitura de PSS falha, o valor anterior deixa de estar disponível.

## CPU

Fontes: `/proc/stat`, `/proc/cpuinfo`, `/proc/loadavg`, `/proc/pressure/cpu`, `/sys/devices/system/cpu/`.

Fórmula de utilização (agregado e por CPU lógica):

```
total = user + nice + system + idle + iowait + irq + softirq + steal
util  = 100 × (Δtotal − Δidle − Δiowait) / Δtotal
```

`guest` e `guest_nice` **não** são somados: já estão incluídos em `user`/`nice`.

`iowait` é tempo em que a CPU esteve ociosa à espera de I/O. **Não** conta como computação ocupada na métrica principal; é exposto em `cpu.iowait`.

A primeira amostra diferencial fica `Unavailable` com o motivo «Aguardando amostra de referência». Reinício de contador → `Stale`.

## Memória

`MemAvailable` define a utilização: `used = MemTotal − MemAvailable`. Buffers, cache, slab, anónima e partilhada são categorias **sobrepostas**, mostradas em separado.

Sem `SwapTotal`, `memory.swap_ratio` é `Unsupported`.

## GPU

Descoberta por `/sys/class/drm/cardN` (não conectores `cardN-…`). Preferência pelo driver `amdgpu`. Não se assume `card0`.

VRAM e `gpu_busy_percent` vêm do sysfs do dispositivo. Temperaturas/potência/ventoinha/frequências vêm do `hwmon` associado. `libdrm` não é usada neste ciclo.

## Armazenamento

Taxas a partir de `/proc/diskstats` (setores × 512) só em `DEVTYPE=disk`, para evitar dupla contagem com partições. Capacidade de filesystems via `statvfs` no ponto de montagem; montagens remotas (nfs, cifs, fuse, …) não são consultadas.

## Rede

`/proc/net/dev` + `/sys/class/net`. Sem ping, DNS ou testes activos. Agregado de overview exclui `lo`.

## Processos

Na thread coletora, antes de `collect()`, passe a lista completa a
`LinuxTelemetryProvider::set_monitored_processes(std::vector<std::pair<std::uint32_t, std::uint64_t>>)`.
Cada par contém PID e `starttime` em **ticks desde o boot**, sem conversão para
milissegundos. A lista vazia remove prioridades. Uma mudança efetiva no conjunto
antecipa a próxima coleta de processos; reordenação e duplicatas não a antecipam.

O coletor enumera os nomes em `/proc` e seleciona até **400 PIDs distintos** por
leitura, incluindo os monitorados. Reserva as vagas deles primeiro e verifica a
identidade exata antes de publicar. Se houver mais de 400 PIDs monitorados
visíveis, só cabem os primeiros 400 enumerados. PIDs encerrados, inacessíveis ou
com início divergente podem deixar vagas vazias. As demais vagas usam uma janela
rotativa sobre PIDs dispersos por hash, com avanço de cerca de um quarto das
vagas por leitura para manter referências de CPU. É uma amostra, não um ranking
global nem um censo. Processos breves podem não ser observados.

O parser de `stat` é comum a processos, ao próprio PerfLens e às suas threads.
Após o último `)` de `comm`, o estado tem índice 0: PPID 1, `minflt` 7, `majflt` 9,
`utime` 11, `stime` 12, threads 17, `starttime` 19 e RSS 21 (páginas).
`CPU % = 100 × Δ(utime + stime) / (CLK_TCK × Δt)` mede o uso de uma CPU lógica
e pode ultrapassar 100 %. Sem referência para o mesmo PID + início, com contador
inválido ou regressivo ou intervalo não positivo, `ProcessRecord::cpu_available`
é falso. Consumidores, inclusive Lua, devem omitir o valor nessa situação; um
delta medido de zero é válido. Na Demo os percentuais fornecidos são disponíveis.

`status` (UID e trocas de contexto), `cgroup` e `io` são lidos na entrada e
renovados após 10 s para identidades contínuas. Uma segunda leitura de `stat`
confere a identidade após ler esses arquivos. `metadata_reused` indica reuso
desses campos; `reused` indica reuso da linha inteira. Permissões insuficientes
ou campos ausentes não geram UID 0 ou I/O zero: os valores indisponíveis são
exibidos como `—`. `io_available` requer os dois contadores, mas a interface pode
mostrar um deles isoladamente. Não são lidos `cmdline` nem `environ`.

## Sensores

`/sys/class/hwmon` e `/sys/class/thermal`. Sem varredura I2C/SMBus. Sem escrita em `*_enable` ou `*_cap`.
