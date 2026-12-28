# Motor Lua de diagnóstico (Ciclo 5)

Lua 5.4.7 está vendido em `third_party/lua-5.4.7` (etiqueta oficial `v5.4.7`, licença MIT em `LICENSE`). Compilação estática no alvo `lua54`. Não há download na compilação. Sem bytecode pré-compilado.

Neste ciclo executam-se **apenas regras internas** embutidas em `src/diagnostics/BuiltinRules.cpp`. Não há carregamento de scripts de terceiros, marketplace nem `require`.

## Sandbox

Cada regra tem um `lua_State` próprio (`LuaRuntime`), allocator limitado (~2 MiB) e hook de instruções (~50 000). Bibliotecas: `base` (reduzida), `math`, `string`, `table`. Recusados: `os`, `io`, `package`, `debug`, `coroutine`, `load`/`dofile`/`require`, bytecode (`luaL_loadbufferx` modo `t`).

O hook não interrompe operações nativas C demoradas. A sandbox é defesa em profundidade.

## API (`ctx`)

Métodos com `:` (self ignorado se o primeiro argumento for tabela):

- `metric(id)` — valor só se `ingestible` (Available + Fresh)
- `stats(id)` — estatísticas C++ já calculadas
- `events(id)` — eventos genéricos
- `correlation(a, b)`
- `available(id)` / `coverage(id)`
- `instrumentation()`
- `processes()` — até 8, só leitura
- `storage()` — discos físicos

Lua não calcula percentis, EWMA nem correlação.

## Dependências de desenvolvimento

Além do Qt 6 `-devel`: compilador C99 para `lua54`. Fedora 45 pode ter Lua 5.5 no sistema; **não** usar essa biblioteca. O PerfLens liga-se ao Lua 5.4 vendido.
