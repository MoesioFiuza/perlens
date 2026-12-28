# Política somente leitura

A aplicação opera sem privilégios e recusa `euid == 0`.

## Proibido (não implementado e não previsto na UI)

- sudo, pkexec, Polkit, daemon privilegiado, unidades systemd.
- Escrita em procfs/sysfs, governors, clocks, voltagens, limites de potência, ventoinhas.
- Alterar Mesa, GRUB, initramfs, módulos, serviços.
- Encerrar, suspender ou alterar prioridade de processos (o painel Processos não oferece esses controlos).
- GameMode, tuned.
- Rede de telemetria ou instalação automática de pacotes.

## Escrita permitida

Apenas ficheiros próprios em XDG (`~/.config/perflens/perflens.ini` via `QSettings`) para tema, movimento reduzido e intervalo.

## Métricas inacessíveis

Se um coletor futuro não puder ler sem privilégios, o contrato é `PermissionDenied` + motivo. Não há bypass.
