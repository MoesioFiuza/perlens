# Coletores Linux — Ciclo 2

Todos os coletores leem ficheiros virtuais com `open(O_RDONLY)`. Não há escrita em procfs/sysfs, nem comandos externos.

## Agendamento

Intervalo base do `CollectionScheduler`: **1000 ms**. `std::jthread` + `stop_token`. Não há compensação em rajada de intervalos perdidos.

| Grupo | Frequência |
| --- | --- |
| CPU, memória, GPU, armazenamento, rede | 1000 ms |
| Sensores e processos | 2000 ms (a cada 2 ticks) |
| Inventário / topologia | descoberta inicial; CPU redescobre se a lista estiver vazia |

A UI coalese snapshots: só o mais recente é aplicado se a thread gráfica atrasar.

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

`/proc/<pid>/stat` e `status` (Uid). Identidade `PID + starttime`. Orçamento de 400 PIDs. CPU% = Δ(utime+stime) / (clk_tck × Δt) × 100 (percentagem de uma CPU lógica). Não lê `cmdline` nem `environ`.

## Sensores

`/sys/class/hwmon` e `/sys/class/thermal`. Sem varredura I2C/SMBus. Sem escrita em `*_enable` ou `*_cap`.
