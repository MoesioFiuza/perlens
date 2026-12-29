#include "PublicApi.hpp"

namespace perflens::scripting {

std::vector<ApiSymbol> public_api_v1() {
    return {
        {"ctx:metric", "ctx:metric(id)", "tabela|nil",
         "id, value, unit, available, status, freshness, reason. Sem séries completas."},
        {"ctx:stats", "ctx:stats(id)", "tabela|nil",
         "n, sufficient, mean, median, ewma, min, max, p95 se válido. Janela atual."},
        {"ctx:events", "ctx:events([id])", "lista", "Até 24 eventos temporais. type, metric, active, observed."},
        {"ctx:correlation", "ctx:correlation(a,b)", "tabela|nil",
         "Evidência C++ pré-calculada (até 8 pares). valid, pearson, spearman, lag, pairs, window_seconds, reason. Sem séries brutas. nil se o par não existir."},
        {"ctx:available", "ctx:available(id)", "boolean", "Verdadeiro só se ingestível (Available+Fresh)."},
        {"ctx:coverage", "ctx:coverage(id)", "tabela", "n e sufficient da janela."},
        {"ctx:entities", "ctx:entities()", "lista", "Identificadores de entidade presentes no pacote."},
        {"ctx:instrumentation", "ctx:instrumentation()", "tabela", "Origem worker; no motor interno collect_ms/engine_ms."},
        {"ctx:processes", "ctx:processes()", "lista", "Até 8 processos: pid, name, cpu, memory. Sem IO bruto extra."},
        {"ctx:storage", "ctx:storage()", "lista",
         "Discos: id, IOPS, fila, busy_percent, busy_percent_raw, latência leitura."},
        {"ctx:frame_event", "ctx:frame_event()", "tabela|nil",
         "Só na investigação de frame: kind, window_seconds, posterior_complete. nil no tick normal."},
        {"ctx:region", "ctx:region(which[, metric])", "lista|nil",
         "which: before, event, after. Estatísticas agregadas, sem séries brutas. nil fora da investigação."},
    };
}

std::vector<MetricHint> documented_metrics() {
    return {
        {"cpu.utilization", "%", "Busy = 1 − idle − iowait"},
        {"cpu.frequency", "MHz", "Média das lógicas visíveis"},
        {"cpu.pressure.some.avg10", "%", "PSI"},
        {"cpu.load.1", "", "Load average 1 min"},
        {"cpu.temperature.package", "°C", "Tctl/package se hwmon"},
        {"cpu.energy.package_watts", "W", "RAPL"},
        {"cpu.governor", "", "Texto em reason"},
        {"cpu.epp", "", "Texto em reason"},
        {"gpu.utilization", "%", "sysfs AMD"},
        {"gpu.temperature", "°C", ""},
        {"gpu.power", "W", ""},
        {"vram.used_ratio", "%", ""},
        {"memory.used_ratio", "%", ""},
        {"memory.pressure.some.avg10", "%", "PSI"},
        {"memory.swap_ratio", "%", ""},
        {"storage.read_bytes_per_s", "B/s", ""},
        {"storage.write_bytes_per_s", "B/s", ""},
        {"storage.read_iops", "/s", "Agregado discos"},
        {"storage.write_iops", "/s", ""},
        {"storage.pressure.some.avg10", "%", "PSI IO"},
        {"network.rx_bytes_per_s", "B/s", ""},
        {"network.tx_bytes_per_s", "B/s", ""},
        {"network.tcp.retrans_per_s", "/s", "Agregado /proc/net/snmp"},
        {"network.sockets.tcp_inuse", "", ""},
    };
}

} // namespace perflens::scripting
