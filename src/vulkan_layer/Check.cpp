#include "frames/Transport.hpp"
#include <vulkan/vk_layer.h>

#include <algorithm>
#include <dlfcn.h>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace perflens::frames;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class T> T symbol(void* lib, const char* name) {
    auto p = reinterpret_cast<T>(::dlsym(lib, name));
    require(p != nullptr, name);
    return p;
}
void loader() {
    auto* lib = ::dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    require(lib, "loader Vulkan não disponível");
    const auto list = symbol<PFN_vkEnumerateInstanceLayerProperties>(lib, "vkEnumerateInstanceLayerProperties");
    std::uint32_t count{};
    require(list(&count, nullptr) == VK_SUCCESS, "contagem das layers");
    std::vector<VkLayerProperties> layers(count);
    require(list(&count, layers.data()) == VK_SUCCESS, "listagem das layers");
    bool found{};
    for (const auto& layer : layers) found |= std::string_view(layer.layerName) == "VK_LAYER_PERFLENS_frame_capture";
    require(found, "manifesto PerfLens não encontrado");
    const auto create = symbol<PFN_vkCreateInstance>(lib, "vkCreateInstance");
    const auto destroy = symbol<PFN_vkDestroyInstance>(lib, "vkDestroyInstance");
    const char* name = "VK_LAYER_PERFLENS_frame_capture";
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.enabledLayerCount = 1;
    ci.ppEnabledLayerNames = &name;
    VkInstance instance{};
    require(create(&ci, nullptr, &instance) == VK_SUCCESS, "criação da instância com layer explícita");
    destroy(instance, nullptr);
    ::dlclose(lib);
    std::cout << "Loader real: manifesto, criação e destruição da instância; sem janela, dispositivo ou renderização.\n";
}

int ik, dk;
void *i_dispatch = &ik, *p_dispatch = &ik, *d_dispatch = &dk, *q_dispatch = &dk, *q2_dispatch = &dk;
const auto instance = reinterpret_cast<VkInstance>(&i_dispatch);
const auto physical = reinterpret_cast<VkPhysicalDevice>(&p_dispatch);
const auto device = reinterpret_cast<VkDevice>(&d_dispatch);
const auto queue = reinterpret_cast<VkQueue>(&q_dispatch);
const auto second_queue = reinterpret_cast<VkQueue>(&q2_dispatch);
unsigned calls{};
const VkPresentInfoKHR* expected{};
const VkAllocationCallbacks* expected_allocator{};
VkResult next_result = VK_SUBOPTIMAL_KHR;
bool forwarded{};
uintptr_t swap_counter = 1;
VKAPI_ATTR VkResult VKAPI_CALL next_instance(const VkInstanceCreateInfo*, const VkAllocationCallbacks*, VkInstance* out) {
    *out = instance; return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL next_destroy_i(VkInstance, const VkAllocationCallbacks*) {}
VKAPI_ATTR VkResult VKAPI_CALL next_device(VkPhysicalDevice, const VkDeviceCreateInfo*, const VkAllocationCallbacks*, VkDevice* out) {
    *out = device; return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL next_destroy_d(VkDevice, const VkAllocationCallbacks*) {}
VKAPI_ATTR void VKAPI_CALL next_queue(VkDevice, std::uint32_t, std::uint32_t index, VkQueue* out) {
    *out = index ? second_queue : queue;
}
VKAPI_ATTR void VKAPI_CALL next_queue2(VkDevice, const VkDeviceQueueInfo2* info, VkQueue* out) {
    *out = info->queueIndex ? second_queue : queue;
}
VKAPI_ATTR VkResult VKAPI_CALL next_present(VkQueue q, const VkPresentInfoKHR* p) {
    ++calls;
    forwarded = (q == queue || q == second_queue) && p == expected;
    if (p->pResults) for (unsigned i = 0; i < p->swapchainCount; ++i)
        p->pResults[i] = i == 0 ? next_result : VK_SUCCESS;
    return next_result;
}
VKAPI_ATTR VkResult VKAPI_CALL next_swap(VkDevice, const VkSwapchainCreateInfoKHR*, const VkAllocationCallbacks* a,
                                         VkSwapchainKHR* out) {
    if (a != expected_allocator) return VK_ERROR_INITIALIZATION_FAILED;
    *out = reinterpret_cast<VkSwapchainKHR>(swap_counter++);
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL next_destroy_s(VkDevice, VkSwapchainKHR, const VkAllocationCallbacks*) {}

#define PROC(name, fn) if (n == #name) return reinterpret_cast<PFN_vkVoidFunction>(fn)
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL mock_device(VkDevice, const char* name) {
    const std::string_view n(name);
    PROC(vkDestroyDevice, next_destroy_d);
    PROC(vkGetDeviceQueue, next_queue);
    PROC(vkGetDeviceQueue2, next_queue2);
    PROC(vkQueuePresentKHR, next_present);
    PROC(vkCreateSwapchainKHR, next_swap);
    PROC(vkDestroySwapchainKHR, next_destroy_s);
    return nullptr;
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL mock_instance(VkInstance, const char* name) {
    const std::string_view n(name);
    PROC(vkCreateInstance, next_instance);
    PROC(vkDestroyInstance, next_destroy_i);
    PROC(vkCreateDevice, next_device);
    PROC(vkGetDeviceProcAddr, mock_device);
    return mock_device(device, name);
}
#undef PROC

struct TestSocket {
    std::string dir, path;
    int fd{-1};
    TestSocket() {
        dir = std::string(std::getenv("XDG_RUNTIME_DIR") ? std::getenv("XDG_RUNTIME_DIR") : "/tmp") + "/pl-check-XXXXXX";
        require(::mkdtemp(dir.data()), "diretório temporário");
        path = dir + "/socket";
    }
    void start() {
        sockaddr_un a{};
        require(address(path, a), "endereço");
        fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        require(fd >= 0 && !::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) && !::chmod(path.c_str(), 0600), "bind");
    }
    Present read() {
        Present p{};
        require(::recv(fd, &p, sizeof(p), MSG_DONTWAIT) == sizeof(p), "registro ausente");
        return p;
    }
    ~TestSocket() { if (fd >= 0) ::close(fd); ::unlink(path.c_str()); ::rmdir(dir.c_str()); }
};

void mock(const char* path, bool receiver) {
    TestSocket socket;
    if (receiver) socket.start();
    ::setenv("PERFLENS_FRAME_SOCKET", socket.path.c_str(), 1);
    auto* lib = ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) throw std::runtime_error(::dlerror());
    const auto negotiate = symbol<PFN_vkNegotiateLoaderLayerInterfaceVersion>(lib, "vkNegotiateLoaderLayerInterfaceVersion");
    VkNegotiateLayerInterface api{};
    api.sType = LAYER_NEGOTIATE_INTERFACE_STRUCT;
    api.loaderLayerInterfaceVersion = 2;
    require(negotiate(&api) == VK_SUCCESS, "negociação");
    VkLayerInstanceLink il{nullptr, mock_instance, nullptr};
    VkLayerInstanceCreateInfo ic{};
    ic.sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO;
    ic.function = VK_LAYER_LINK_INFO;
    ic.u.pLayerInfo = &il;
    VkInstanceCreateInfo inst{};
    inst.pNext = &ic;
    VkInstance i{};
    require(reinterpret_cast<PFN_vkCreateInstance>(api.pfnGetInstanceProcAddr(nullptr, "vkCreateInstance"))(
        &inst, nullptr, &i) == VK_SUCCESS && i == instance && ic.u.pLayerInfo == nullptr, "instância");
    VkLayerDeviceLink dl{nullptr, mock_instance, mock_device};
    VkLayerDeviceCreateInfo dc{};
    dc.sType = VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO;
    dc.function = VK_LAYER_LINK_INFO;
    dc.u.pLayerInfo = &dl;
    VkDeviceCreateInfo dev{};
    dev.pNext = &dc;
    VkDevice d{};
    require(reinterpret_cast<PFN_vkCreateDevice>(api.pfnGetInstanceProcAddr(i, "vkCreateDevice"))(
        physical, &dev, nullptr, &d) == VK_SUCCESS && d == device && dc.u.pLayerInfo == nullptr, "dispositivo");
    auto get = [&]<class F>(const char* n) { return reinterpret_cast<F>(api.pfnGetDeviceProcAddr(d, n)); };
    VkQueue q{}, q2{};
    get.operator()<PFN_vkGetDeviceQueue>("vkGetDeviceQueue")(d, 0, 0, &q);
    VkDeviceQueueInfo2 qi{};
    qi.queueIndex = 1;
    get.operator()<PFN_vkGetDeviceQueue2>("vkGetDeviceQueue2")(d, &qi, &q2);
    const auto cs = get.operator()<PFN_vkCreateSwapchainKHR>("vkCreateSwapchainKHR");
    const auto ds = get.operator()<PFN_vkDestroySwapchainKHR>("vkDestroySwapchainKHR");
    VkAllocationCallbacks allocator{};
    expected_allocator = &allocator;
    VkSwapchainCreateInfoKHR si{};
    VkSwapchainKHR swaps[2]{};
    require(cs(d, &si, &allocator, &swaps[0]) == VK_SUCCESS && cs(d, &si, &allocator, &swaps[1]) == VK_SUCCESS, "swapchains");
    std::uint32_t images[]{3, 5};
    VkResult results[2]{};
    VkPresentInfoKHR info{};
    info.swapchainCount = 2;
    info.pSwapchains = swaps;
    info.pImageIndices = images;
    info.pResults = results;
    info.pNext = &allocator; // opaque sentinel forwarded unchanged by pointer identity
    expected = &info;
    const auto present = get.operator()<PFN_vkQueuePresentKHR>("vkQueuePresentKHR");
    require(present(q, &info) == VK_SUBOPTIMAL_KHR && forwarded, "encaminhamento");
    if (receiver) {
        const auto first = socket.read();
        require(first.sequence == 1 && first.target_count == 2 && first.targets[0].swapchain
                && first.targets[0].swapchain != first.targets[1].swapchain && first.targets[1].image == 5
                && first.targets[0].result == VK_SUBOPTIMAL_KHR && first.targets[1].result == VK_SUCCESS,
                "registro com múltiplos alvos");
        ds(d, swaps[0], &allocator);
        const auto old = swaps[0];
        swap_counter = reinterpret_cast<uintptr_t>(old);
        require(cs(d, &si, &allocator, &swaps[0]) == VK_SUCCESS, "recriação");
        require(swaps[0] == old, "fixture não reutilizou o handle");
        next_result = VK_ERROR_OUT_OF_DATE_KHR;
        require(present(q2, &info) == VK_ERROR_OUT_OF_DATE_KHR, "erro do driver");
        const auto next = socket.read();
        require(next.queue != first.queue && next.sequence == 1 && next.targets[0].swapchain != first.targets[0].swapchain
                && !(next.flags & individual_results) && next.result == VK_ERROR_OUT_OF_DATE_KHR, "fila e swapchain independentes");
        next_result = VK_SUCCESS;
    }

    // CPU-only microbenchmark of the mock driver path, not a graphics benchmark.
    std::vector<std::uint64_t> direct, hook, publish_cost, hook_cost;
    for (unsigned j = 0; j < 8192; ++j) {
        auto start = monotonic_ns();
        require(next_present(q, &info) == next_result, "baseline");
        direct.push_back(monotonic_ns() - start);
        start = monotonic_ns();
        require(present(q, &info) == next_result, "hook");
        hook.push_back(monotonic_ns() - start);
        if (receiver) {
            const auto packet = socket.read();
            if (packet.previous_send_ns) publish_cost.push_back(packet.previous_send_ns);
            if (packet.previous_intercept_ns) hook_cost.push_back(packet.previous_intercept_ns);
        }
    }
    const auto report = [](const char* name, auto& v) {
        if (v.empty()) return;
        std::ranges::sort(v);
        std::cout << name << " média_us=" << std::accumulate(v.begin(), v.end(), 0.0) / v.size() / 1000
                  << " p99_us=" << v[(v.size() * 99 + 99) / 100 - 1] / 1000. << '\n';
    };
    report("Direto (inclui medição)", direct);
    report(receiver ? "Hook ativo (inclui medição)" : "Hook sem receiver (inclui medição)", hook);
    report("Publicação amostrada", publish_cost);
    report("Interceptação amostrada (sem driver)", hook_cost);
    if (receiver) {
        for (int j = 0; j < 256; ++j) require(present(q, &info) == next_result, "saturação alterou retorno");
        Present discarded{};
        while (::recv(socket.fd, &discarded, sizeof(discarded), MSG_DONTWAIT) >= 0) {}
        require(present(q, &info) == next_result && socket.read().dropped > 0, "perdas não contabilizadas");
        ::close(socket.fd);
        socket.fd = -1;
        require(present(q, &info) == next_result && present(q, &info) == next_result, "desconexão alterou retorno");
    }
    for (auto s : swaps) ds(d, s, &allocator);
    get.operator()<PFN_vkDestroyDevice>("vkDestroyDevice")(d, nullptr);
    reinterpret_cast<PFN_vkDestroyInstance>(api.pfnGetInstanceProcAddr(i, "vkDestroyInstance"))(i, nullptr);
    ::dlclose(lib);
    std::cout << "Cadeia simulada: OK, chamadas encaminhadas=" << calls << '\n';
}
}

int main(int argc, char** argv) try {
    if (::geteuid() == 0 || argc < 2) return 2;
    if (std::string_view(argv[1]) == "--loader") loader();
    else mock(argv[1], argc == 2);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
