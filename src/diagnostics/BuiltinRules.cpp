#include "BuiltinRules.hpp"

namespace perflens::diagnostics {
namespace {

constexpr std::string_view kCpuPressure = R"LUA(
return {
  id = "cpu.pressure", version = 1, name = "Pressão de CPU", category = "cpu",
  window_seconds = 60, interval_seconds = 5, min_observations = 8,
  required_metrics = { "cpu.utilization" },
  evaluate = function(ctx)
    local m = ctx:metric("cpu.utilization")
    if not m or not m.available then return nil end
    local psi = ctx:metric("cpu.pressure.some.avg10")
    local load = ctx:metric("cpu.load.1")
    local st = ctx:stats("cpu.utilization")
    if not st or not st.sufficient then return nil end
    if m.value < 70 and (not psi or not psi.available or psi.value < 8) then return nil end
    if st.n < 8 then return nil end
    return {
      entity = "cpu",
      title = "Atividade elevada da CPU",
      observation = string.format("Busy %.1f %% (EWMA %.1f %%). PSI some %s. Load1 %s.",
        m.value, st.ewma,
        (psi and psi.available) and string.format("%.1f %%", psi.value) or "indisponível",
        (load and load.available) and string.format("%.2f", load.value) or "indisponível"),
      hypothesis = "Carga de usuário ou sistema elevada nesta janela. Não implica falha.",
      limitations = "Busy exclui idle e iowait. Sem frametime. Topologia SMT pode inflacionar a percentagem aparente.",
      investigate = "Abrir o painel Processos e cruzar com PSI e load.",
      evidence = { "cpu.utilization", "cpu.pressure.some.avg10", "cpu.load.1" }
    }
  end
}
)LUA";

constexpr std::string_view kCpuFrequency = R"LUA(
return {
  id = "cpu.frequency", version = 1, name = "Frequência", category = "cpu",
  window_seconds = 60, interval_seconds = 5, required_metrics = { "cpu.frequency", "cpu.utilization" },
  evaluate = function(ctx)
    local f = ctx:metric("cpu.frequency")
    local u = ctx:metric("cpu.utilization")
    local t = ctx:metric("cpu.temperature.package")
    local g = ctx:metric("cpu.governor")
    if not f or not f.available or not u or not u.available then return nil end
    local gov = (g and g.available and g.reason) or "desconhecido"
    if u.value > 40 and f.value < 2200 then
      return {
        entity = "cpu",
        title = "Frequência baixa sob carga",
        observation = string.format("Frequência média reportada %.0f MHz com busy %.1f %% (governor %s).", f.value, u.value, gov),
        hypothesis = "O pedido de desempenho pode estar limitado por política (governor/EPP) ou por termal. Isto não prova throttling.",
        limitations = "Frequência sysfs não é clock efetivo. RAPL: acesso restrito.",
        investigate = "Comparar Tctl, EPP e limites min/max observados.",
        evidence = { "cpu.frequency", "cpu.utilization", "cpu.governor" }
      }
    end
    return nil
  end
}
)LUA";

constexpr std::string_view kGpuStarvation = R"LUA(
return {
  id = "gpu.starvation", version = 1, name = "GPU subutilizada", category = "gpu",
  window_seconds = 60, interval_seconds = 5, min_observations = 3, required_metrics = { "gpu.utilization", "cpu.utilization" },
  evaluate = function(ctx)
    local g = ctx:metric("gpu.utilization")
    local c = ctx:metric("cpu.utilization")
    if not g or not g.available then return nil end
    local st = ctx:stats("gpu.utilization")
    if not st or not st.sufficient then return nil end
    local corr = ctx:correlation("cpu.utilization", "gpu.utilization")
    local io = ctx:metric("storage.pressure.some.avg10")
    if g.value > 25 then return nil end
    if not c or not c.available or c.value < 55 then return nil end
    return {
      entity = "gpu",
      title = "Baixo uso da GPU com CPU ocupada",
      observation = string.format("GPU %.1f %% enquanto CPU %.1f %%. Correlação CPU×GPU: %s.",
        g.value, c.value, (corr and corr.valid) and string.format("r=%.2f", corr.pearson) or "insuficiente"),
      hypothesis = "A GPU pode estar à espera de trabalho da CPU ou de I/O. Sem frametime não se afirma gargalo de jogo.",
      limitations = "Sem captura de frametime nem GPU por processo. PSI de I/O " .. ((io and io.available) and string.format("%.1f %%", io.value) or "ausente") .. ".",
      investigate = "Ver eventos de queda da GPU na análise temporal e PSI de CPU/I/O.",
      evidence = { "gpu.utilization", "cpu.utilization" }
    }
  end
}
)LUA";

constexpr std::string_view kGpuMemory = R"LUA(
return {
  id = "gpu.memory", version = 1, name = "Memória gráfica", category = "gpu",
  window_seconds = 60, interval_seconds = 5, required_metrics = { "vram.used_ratio" },
  evaluate = function(ctx)
    local v = ctx:metric("vram.used_ratio")
    local gtt = ctx:metric("gtt.used_ratio")
    if not v or not v.available then return nil end
    local st = ctx:stats("vram.used_ratio")
    if v.value < 80 then return nil end
    return {
      entity = "gpu",
      title = "Uso elevado de VRAM",
      observation = string.format("VRAM %.1f %% (EWMA %s). GTT %s.",
        v.value, (st and st.sufficient) and string.format("%.1f %%", st.ewma) or "n/d",
        (gtt and gtt.available) and string.format("%.1f %%", gtt.value) or "indisponível"),
      hypothesis = "Ocupação alta de framebuffer. Workloads 3D e compute ocupam VRAM de propósito.",
      limitations = "Sem GPU por processo. GTT não é VRAM.",
      investigate = "Confirmar se a ocupação é estável ou crescente na janela temporal.",
      evidence = { "vram.used_ratio", "gtt.used_ratio" }
    }
  end
}
)LUA";

constexpr std::string_view kMemoryPressure = R"LUA(
return {
  id = "memory.pressure", version = 1, name = "Pressão de memória", category = "memory",
  window_seconds = 60, interval_seconds = 5, required_metrics = { "memory.used_ratio" },
  evaluate = function(ctx)
    local used = ctx:metric("memory.used_ratio")
    local psi = ctx:metric("memory.pressure.some.avg10")
    local maj = ctx:metric("memory.faults.maj_per_s")
    local sin = ctx:metric("memory.swap_in_per_s")
    if not used or not used.available then return nil end
    local function high(m, limit) return m and m.available and m.value >= limit end
    local function reading(m, unit) return m and m.available and string.format("%.1f%s", m.value, unit) or "—" end
    if used.value < 85 and not high(psi, 8) and not high(maj, 20) and not high(sin, 10) then return nil end
    return {
      entity = "memory",
      title = "Sinais de pressão de memória",
      observation = string.format("RAM em uso %.1f %%. PSI some %s. Major faults %s. Swap-in %s.",
        used.value, reading(psi, " %"), reading(maj, "/s"), reading(sin, "/s")),
      hypothesis = "Pode haver reclamação de páginas ou paging. Cache Linux não é desperdício; used usa MemAvailable.",
      limitations = "Swap ocupado isolado não prova pressão. zram pode absorver paging.",
      investigate = "Cruzar PSI full, Dirty/Writeback e processos por RSS.",
      evidence = { "memory.used_ratio", "memory.pressure.some.avg10", "memory.faults.maj_per_s" }
    }
  end
}
)LUA";

constexpr std::string_view kIoContention = R"LUA(
return {
  id = "io.contention", version = 1, name = "Contenção de I/O", category = "storage",
  window_seconds = 60, interval_seconds = 5, required_metrics = { "storage.pressure.some.avg10" },
  evaluate = function(ctx)
    local psi = ctx:metric("storage.pressure.some.avg10")
    if not psi or not psi.available or psi.value < 5 then return nil end
    local disks = ctx:storage()
    local detail = ""
    if disks then
      for i = 1, #disks do
        local d = disks[i]
        detail = detail .. string.format(" %s: fila %s, ocupação %s, latência %s.", d.id or "?",
          d.queue_depth and string.format("%.2f", d.queue_depth) or "—",
          d.busy_percent and string.format("%.0f %%", d.busy_percent) or "—",
          d.read_latency_ms and string.format("%.2f ms", d.read_latency_ms) or "—")
      end
    end
    return {
      entity = "storage",
      title = "Pressão de I/O",
      observation = string.format("PSI I/O some %.1f %%.%s", psi.value, detail),
      hypothesis = "Tarefas estão a bloquear em I/O. Ocupação derivada de io_ticks está limitada a 100%; paralelismo NVMe não é ocupação acima de 100%.",
      limitations = "Latência média = Δticks/Δios. Profundidade = Δtime_in_queue/Δt. Sem SMART.",
      investigate = "Ver throughput/IOPS por disco físico, não por partição.",
      evidence = { "storage.pressure.some.avg10", "storage.read_bytes_per_s" }
    }
  end
}
)LUA";

constexpr std::string_view kThermal = R"LUA(
return {
  id = "thermal.behavior", version = 1, name = "Comportamento térmico", category = "sensors",
  window_seconds = 60, interval_seconds = 10, required_metrics = { "cpu.temperature.package" },
  evaluate = function(ctx)
    local t = ctx:metric("cpu.temperature.package")
    local u = ctx:metric("cpu.utilization")
    local f = ctx:metric("cpu.frequency")
    if not t or not t.available then return nil end
    if t.value < 80 then return nil end
    return {
      entity = "cpu",
      title = "Temperatura de package elevada",
      observation = string.format("Tctl/package %.1f °C. Busy %s. Freq %s.",
        t.value,
        (u and u.available) and string.format("%.1f %%", u.value) or "n/d",
        (f and f.available) and string.format("%.0f MHz", f.value) or "n/d"),
      hypothesis = "A carga térmica está alta neste instante. Sem Tdie crit do hwmon não se afirma throttling.",
      limitations = "Não existe limiar térmico universal. Usar apenas limites expostos pelo sensor.",
      investigate = "Confrontar com sensors hwmon (crit) e RAPL se legível.",
      evidence = { "cpu.temperature.package", "cpu.utilization" }
    }
  end
}
)LUA";

constexpr std::string_view kNetwork = R"LUA(
return {
  id = "network.quality", version = 1, name = "Qualidade de rede", category = "network",
  window_seconds = 60, interval_seconds = 10, required_metrics = { "network.tcp.retrans_per_s" },
  evaluate = function(ctx)
    local re = ctx:metric("network.tcp.retrans_per_s")
    if not re or not re.available or re.value < 2 then return nil end
    return {
      entity = "network",
      title = "Retransmissões TCP agregadas",
      observation = string.format("RetransSegs %.2f/s (agregado do sistema).", re.value),
      hypothesis = "Pode haver perda ou congestionamento algures no caminho. Não atribuir a uma interface sem evidência.",
      limitations = "Estatística SNMP agregada. Sem ping. Sem mapeamento por processo.",
      investigate = "Ver erros/descartes por interface no painel Rede.",
      evidence = { "network.tcp.retrans_per_s" }
    }
  end
}
)LUA";

constexpr std::string_view kProcess = R"LUA(
return {
  id = "process.contention", version = 1, name = "Contenção por processo", category = "processes",
  window_seconds = 60, interval_seconds = 10, required_metrics = { "cpu.utilization" },
  evaluate = function(ctx)
    local procs = ctx:processes()
    if not procs or not procs[1] then return nil end
    local p = procs[1]
    if not p.cpu or p.cpu < 25 or not p.starttime then return nil end
    return {
      entity = string.format("%s:%s", tostring(p.pid), tostring(p.starttime)),
      title = "Processo com uso elevado de CPU",
      observation = string.format("%s (PID %s) · CPU %.1f %% · RSS %s",
        p.name or "?", tostring(p.pid), p.cpu, p.memory and string.format("%.0f MiB", p.memory / 1048576) or "—"),
      hypothesis = "Um processo visível concentra tempo de CPU nesta amostra. Não é classificação de malware nem justificação para o terminar.",
      limitations = "Lista limitada aos processos legíveis. Identidade PID+starttime. Sem I/O se /proc/pid/io for acesso restrito.",
      investigate = "Confirmar persistência na tabela sem reset de seleção.",
      evidence = { "cpu.utilization" }
    }
  end
}
)LUA";

constexpr std::string_view kHealth = R"LUA(
return {
  id = "telemetry.health", version = 1, name = "Saúde da telemetria", category = "system",
  window_seconds = 60, interval_seconds = 15, required_metrics = {},
  evaluate = function(ctx)
    local inst = ctx:instrumentation()
    local cpu = ctx:metric("cpu.utilization")
    local rapl = ctx:metric("cpu.energy.package_watts")
    local notes = {}
    if not cpu or not cpu.available then notes[#notes+1] = "CPU sem amostra fresca" end
    if inst and (inst.dropped or 0) > 0 then notes[#notes+1] = string.format("snapshots descartados %s", tostring(inst.dropped)) end
    if inst and (inst.collect_ms or 0) > 80 then notes[#notes+1] = string.format("coleta %.0f ms", inst.collect_ms) end
    if rapl and rapl.status == "permission-denied" then notes[#notes+1] = "RAPL: acesso restrito" end
    if #notes == 0 then return nil end
    return {
      entity = "instrument",
      title = "Limitações da instrumentação",
      observation = table.concat(notes, "; ") .. ".",
      hypothesis = "A cobertura da sessão está incompleta ou o custo de coleta está elevado. Unsupported/permission-denied não são falhas da máquina.",
      limitations = "Métrica ausente ≠ zero. Reused/stale não entram nas estatísticas.",
      investigate = "Secção Instrumentação no painel Sistema.",
      evidence = { "cpu.utilization" }
    }
  end
}
)LUA";

constexpr std::string_view kDemoFault = R"LUA(
return {
  id = "demo.fault", version = 1, name = "Falha controlada", category = "system",
  window_seconds = 30, interval_seconds = 5, required_metrics = {},
  evaluate = function(ctx)
    error("falha controlada da regra de demonstração")
  end
}
)LUA";

} // namespace

constexpr std::string_view kFrameContext = R"LUA(
return {
  id = "frame.context", version = 1, name = "Contexto de frame", category = "frame",
  window_seconds = 5, interval_seconds = 3600, min_observations = 0,
  required_metrics = {},
  evaluate = function(ctx)
    local ev = ctx:frame_event()
    if not ev then return nil end
    local gpu = ctx:region("event", "gpu.utilization")
    local g = gpu and gpu[1]
    local after = ctx:region("after", "frametime.ms")
    local rec = after and after[1]
    return {
      entity = "frame",
      title = "Contexto do evento",
      observation = string.format("Janela %d s. Posterior %s.",
        ev.window_seconds, ev.posterior_complete and "completo" or "incompleto"),
      hypothesis = "Associação temporal. Não é causa.",
      limitations = (not ev.posterior_complete) and "Sem recuperação confirmada."
        or ((g and g.n or 0) < 3 and "GPU com poucas amostras." or "Correlação não implica causalidade."),
      investigate = "Comparar antes, durante e depois.",
      evidence = { "frametime.ms", "gpu.utilization" }
    }
  end
}
)LUA";

std::vector<std::pair<std::string_view, std::string_view>> builtin_rule_sources(bool demonstration) {
    std::vector<std::pair<std::string_view, std::string_view>> out{
        {"cpu_pressure.lua", kCpuPressure},
        {"cpu_frequency.lua", kCpuFrequency},
        {"gpu_starvation.lua", kGpuStarvation},
        {"gpu_memory.lua", kGpuMemory},
        {"memory_pressure.lua", kMemoryPressure},
        {"io_contention.lua", kIoContention},
        {"thermal_behavior.lua", kThermal},
        {"network_quality.lua", kNetwork},
        {"process_contention.lua", kProcess},
        {"telemetry_health.lua", kHealth},
        {"frame_context.lua", kFrameContext},
    };
    if (demonstration) {
        out.emplace_back("demo_fault.lua", kDemoFault);
    }
    return out;
}

} // namespace perflens::diagnostics
