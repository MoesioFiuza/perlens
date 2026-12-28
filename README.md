# perflens.

Linux Performance Instrumentation — aplicação desktop open source para observabilidade de desempenho em Linux.

**Simetria na estrutura. Expressividade na geometria. Precisão nos dados.**

Ciclo 2: coletores Linux somente leitura (procfs/sysfs/hwmon) sobre a fundação do Ciclo 1. Sem qualquer mecanismo que altere o sistema operativo.

## Stack

- C++23
- Qt 6 (Quick, QML, Quick Controls Basic, Scene Graph)
- CMake + Ninja
- Lua 5.4.7 vendido (`third_party/lua-5.4.7`, API C oficial, MIT)
- SQLite 3 (API C, `sqlite-devel`)
- Biblioteca padrão do C++

## Dependências (Fedora)

Runtime deste ambiente: Qt 6.12. Para **compilar** a interface é necessário o pacote de desenvolvimento (cabeçalhos e `moc`):

```bash
sudo dnf install gcc-c++ cmake ninja-build \
  qt6-qtbase-devel qt6-qtdeclarative-devel \
  qt6-qtshadertools-devel qt6-qtsvg-devel sqlite-devel
```

O projecto **não** instala pacotes automaticamente.

## Compilação

```bash
cmake --preset debug
cmake --build --preset debug
```

Preset `release` equivalente. O núcleo (`perflens_core` e `perflens_core_check`) e a janela `perflens` compilam com os pacotes `-devel` acima.

## Execução

```bash
./build/debug/perflens
./build/debug/perflens --demo
```

`--demo` activa dados sintéticos **rotulados**. Sem essa opção, a UI mostra indisponibilidade. Não executar como root: o processo termina com código 2.

Atalhos: `1`–`9` painéis, `Ctrl+L` tema.

## Segurança

Somente leitura relativamente ao sistema. Ver [docs/security/read-only-policy.md](docs/security/read-only-policy.md).

## Estado actual

Ciclo 6 (0.6.0): gravação, persistência SQLite, reprodução e comparação de sessões. Kaleidoscope V3 intacto.

Não implementado: scripts de terceiros, marketplace de regras, frametime, eBPF, `perf_event_open`, gravação persistente, black box, optimização automática.

## Documentação

- [Arquitectura](docs/architecture/overview.md)
- [Contratos de telemetria](docs/architecture/telemetry-contracts.md)
- [Design system](docs/design/design-system.md)
- [Linguagem geométrica](docs/design/geometry-language.md)
- [Somente leitura](docs/security/read-only-policy.md)

## Fontes

Barlow Condensed, Inter e IBM Plex Mono estão empacotadas sob SIL OFL 1.1 (`resources/fonts/licenses/`).
