# Coletores Linux — Ciclo 2

Todos os coletores leem ficheiros virtuais com `open(O_RDONLY)`. Não há escrita em procfs/sysfs, nem comandos externos.

## Agendamento

O `CollectionScheduler` mantém o intervalo do perfil (1000 ms normal, 250 ms gráfico). Grupos independentes marcam `Reused` quando o período do grupo ainda não venceu; amostras reutilizadas não entram na história.

| Grupo | Perfil normal | Perfil gráfico |
| --- | --- | --- |
| CPU, GPU (utilização), armazenamento | 1000 ms | 250 ms |
| RAM, VRAM/GTT | 1000 ms | 500 ms |
| Rede, política de CPU | 1000 ms / 5 s | 1000 ms / 5 s (sem aumento) |
| Ligação PCIe | 10 s | 10 s |
| Sensores hwmon e térmico da GPU | 2000 ms | 1000 ms |
| Processos | 2000 ms | 2000 ms |
| Inventário de sensores | 30 s | 30 s |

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
