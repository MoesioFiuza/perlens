#include "Templates.hpp"

namespace perflens::scripting {
namespace {

constexpr std::string_view kCpu = R"LUA(
-- Template: pressão de CPU. Não é diagnóstico universal.
return {
  id = "template.cpu_pressure", version = 1, name = "Pressão de CPU",
  evaluate = function(ctx)
    local m = ctx:metric("cpu.utilization")
    local psi = ctx:metric("cpu.pressure.some.avg10")
    if not m or not m.available then return nil end
    local st = ctx:stats("cpu.utilization")
    if not st or not st.sufficient then return nil end
    if m.value < 70 then return nil end
    return {
      entity = "cpu",
      title = "Atividade elevada de CPU",
      observation = string.format("Busy %.1f %% EWMA %.1f %% PSI %s", m.value, st.ewma,
        (psi and psi.available) and string.format("%.1f", psi.value) or "n/d"),
      hypothesis = "Carga sustentada nesta janela. Não implica falha.",
      limitations = "Template ilustrativo. Sem FPS/frametime.",
      evidence = { "cpu.utilization", "cpu.pressure.some.avg10" }
    }
  end
}
)LUA";

constexpr std::string_view kGpu = R"LUA(
return {
  id = "template.gpu", version = 1, name = "Comportamento da GPU",
  evaluate = function(ctx)
    local u = ctx:metric("gpu.utilization")
    local t = ctx:metric("gpu.temperature")
    local p = ctx:metric("gpu.power")
    if not u or not u.available then return nil end
    return {
      entity = "gpu",
      title = "Amostra de GPU",
      observation = string.format("Utilização %.1f %%  temp %s  potência %s",
        u.value,
        (t and t.available) and string.format("%.0f °C", t.value) or "n/d",
        (p and p.available) and string.format("%.0f W", p.value) or "n/d"),
      hypothesis = "Descreve o estado observado, sem causa.",
      limitations = "Template. Cobertura AMD sysfs.",
      evidence = { "gpu.utilization", "gpu.temperature", "gpu.power" }
    }
  end
}
)LUA";

constexpr std::string_view kMem = R"LUA(
return {
  id = "template.memory", version = 1, name = "Pressão de memória",
  evaluate = function(ctx)
    local r = ctx:metric("memory.used_ratio")
    local psi = ctx:metric("memory.pressure.some.avg10")
    if not r or not r.available then return nil end
    if r.value < 85 and (not psi or not psi.available or psi.value < 5) then return nil end
    return {
      entity = "memory",
      title = "Memória sob pressão",
      observation = string.format("RAM %.1f %%  PSI some %s", r.value,
        (psi and psi.available) and string.format("%.1f %%", psi.value) or "n/d"),
      hypothesis = "Ocupação ou PSI elevados nesta janela.",
      limitations = "Cache conta como usada. Template.",
      evidence = { "memory.used_ratio", "memory.pressure.some.avg10" }
    }
  end
}
)LUA";

constexpr std::string_view kStor = R"LUA(
return {
  id = "template.storage", version = 1, name = "Contenção de armazenamento",
  evaluate = function(ctx)
    local disks = ctx:storage()
    local psi = ctx:metric("storage.pressure.some.avg10")
    local busy = 0
    if disks and disks[1] then busy = disks[1].busy_percent_raw or disks[1].busy_percent or 0 end
    return {
      entity = "storage",
      title = "I/O observado",
      observation = string.format("Ocupação bruta %.1f %%  PSI IO %s", busy,
        (psi and psi.available) and string.format("%.1f %%", psi.value) or "n/d"),
      hypothesis = "Contenção possível se ocupação e PSI coincidirem. Não prova causa.",
      limitations = "io_ticks bruto pode exceder 100 %. Template.",
      evidence = { "storage.pressure.some.avg10" }
    }
  end
}
)LUA";

constexpr std::string_view kTherm = R"LUA(
return {
  id = "template.thermal", version = 1, name = "Comportamento térmico",
  evaluate = function(ctx)
    local cpu = ctx:metric("cpu.temperature.package")
    local gpu = ctx:metric("gpu.temperature")
    if (not cpu or not cpu.available) and (not gpu or not gpu.available) then return nil end
    return {
      entity = "thermal",
      title = "Temperaturas observadas",
      observation = string.format("CPU %s  GPU %s",
        (cpu and cpu.available) and string.format("%.0f °C", cpu.value) or "n/d",
        (gpu and gpu.available) and string.format("%.0f °C", gpu.value) or "n/d"),
      hypothesis = "Leitura hwmon. Sem limiar universal.",
      limitations = "Template. Tctl ≠ temperatura de núcleo único.",
      evidence = { "cpu.temperature.package", "gpu.temperature" }
    }
  end
}
)LUA";

constexpr std::string_view kNet = R"LUA(
return {
  id = "template.network", version = 1, name = "Qualidade de rede",
  evaluate = function(ctx)
    local rx = ctx:metric("network.rx_bytes_per_s")
    local re = ctx:metric("network.tcp.retrans_per_s")
    if not rx or not rx.available then return nil end
    return {
      entity = "network",
      title = "Rede observada",
      observation = string.format("Rx %.0f B/s  retrans %s /s", rx.value,
        (re and re.available) and string.format("%.2f", re.value) or "n/d"),
      hypothesis = "Retransmissões agregadas do sistema, não por interface.",
      limitations = "Wi-Fi inativo não é alerta.",
      evidence = { "network.rx_bytes_per_s", "network.tcp.retrans_per_s" }
    }
  end
}
)LUA";

constexpr std::string_view kCompile = R"LUA(
return {
  id = "template.compile", version = 1, name = "Investigação de compilação",
  evaluate = function(ctx)
    local procs = ctx:processes()
    local cpu = ctx:metric("cpu.utilization")
    local names = {}
    if procs then
      for i = 1, #procs do
        names[#names+1] = procs[i].name
      end
    end
    return {
      entity = "cpu",
      title = "Processos no topo",
      observation = string.format("CPU %.1f %%  topo %s",
        (cpu and cpu.available) and cpu.value or -1,
        table.concat(names, ", ")),
      hypothesis = "Cruze nomes com a carga. Compilação é uma hipótese, não um fato.",
      limitations = "Apenas até 8 processos. Sem eBPF. Template.",
      evidence = { "cpu.utilization" }
    }
  end
}
)LUA";

constexpr std::string_view kDerived = R"LUA(
return {
  id = "template.derived", version = 1, name = "Métrica derivada",
  evaluate = function(ctx)
    local cpu = ctx:metric("cpu.utilization")
    local ram = ctx:metric("memory.used_ratio")
    if not cpu or not cpu.available or not ram or not ram.available then return nil end
    return {
      metrics = {
        {
          id = "custom.cpu_ram_sum",
          name = "Soma CPU+RAM",
          unit = "%",
          value = cpu.value + ram.value,
          entity = "session",
          availability = "derived"
        }
      }
    }
  end
}
)LUA";

constexpr std::string_view kSession = R"LUA(
return {
  id = "template.session", version = 1, name = "Análise de sessão gravada",
  evaluate = function(ctx)
    local st = ctx:stats("cpu.utilization")
    local cov = ctx:coverage("cpu.utilization")
    if not st then
      return {
        entity = "session",
        title = "Janela sem estatística de CPU",
        observation = "A sessão ou janela não tem stats de cpu.utilization.",
        hypothesis = "Selecione uma janela com amostras suficientes.",
        limitations = "Não substitui diagnósticos históricos originais.",
        evidence = { "cpu.utilization" }
      }
    end
    return {
      entity = "session",
      title = "Resumo da janela",
      observation = string.format("n=%d mean=%.1f ewma=%.1f suficiente=%s",
        st.n, st.mean, st.ewma, tostring(st.sufficient)),
      hypothesis = "Estatística da janela selecionada, não da sessão completa.",
      limitations = "Template. Preserva lacunas. Análise nova, não reescrita histórica.",
      evidence = { "cpu.utilization" }
    }
  end
}
)LUA";

} // namespace

const std::vector<TemplateScript>& templates() {
    static const std::vector<TemplateScript> all{
        {"template.cpu_pressure", "Pressão de CPU", "Ilustrativo; não universal.", kCpu},
        {"template.gpu", "Comportamento da GPU", "Ilustrativo.", kGpu},
        {"template.memory", "Pressão de memória", "Ilustrativo.", kMem},
        {"template.storage", "Contenção de armazenamento", "Usa io_ticks bruto.", kStor},
        {"template.thermal", "Comportamento térmico", "Ilustrativo.", kTherm},
        {"template.network", "Qualidade de rede", "Retrans agregado.", kNet},
        {"template.compile", "Investigação de compilação", "Hipótese apenas.", kCompile},
        {"template.derived", "Métrica derivada personalizada", "Namespace custom.", kDerived},
        {"template.session", "Análise de sessão gravada", "Janela, não sessão completa.", kSession},
    };
    return all;
}

} // namespace perflens::scripting
