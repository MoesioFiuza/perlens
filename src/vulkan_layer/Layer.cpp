#include "frames/Transport.hpp"
#include "frames/Endpoint.hpp"
#include <vulkan/vk_layer.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#define ENTRY VKAPI_ATTR
#define CALL VKAPI_CALL
#define EXPORT __attribute__((visibility("default")))

namespace {
using namespace perflens::frames;
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<unsigned>::is_always_lock_free);
struct Instance {
    void* key;
    VkInstance handle;
    PFN_vkGetInstanceProcAddr next;
    PFN_GetPhysicalDeviceProcAddr physical;
    std::uint64_t id;
};
struct Device {
    void* key;
    VkDevice handle;
    PFN_vkGetDeviceProcAddr next;
    PFN_vkQueuePresentKHR present;
    std::uint64_t instance, id;
};
struct Queue {
    VkQueue handle;
    VkDevice device;
    std::uint64_t id;
    std::atomic<std::uint64_t> seq{}, lost{}, send_ns{}, intercept_ns{}, published_generation{};
};
struct Swap {
    VkDevice device;
    VkSwapchainKHR handle;
    std::uint64_t id;
};
struct Dispatch {
    std::vector<Instance> instances;
    std::vector<Device> devices;
    std::vector<std::shared_ptr<Queue>> queues;
    std::vector<Swap> swaps;
};

// Readers never wait, and only hold the guard for metadata lookups, not driver calls.
// Sequential consistency orders entering readers against publication and reclamation.
struct Registry {
    std::atomic<Dispatch*> current{new Dispatch};
    std::atomic<unsigned> readers{};
    std::mutex writes;
    ~Registry() { delete current.load(); }
    struct Read {
        Registry& registry;
        const Dispatch* operator->() const { return view; }
        explicit Read(Registry& r) : registry(r) { ++registry.readers; view = registry.current.load(); }
        ~Read() { --registry.readers; }
        const Dispatch* view{};
    };
    template<class F> void change(F&& f) {
        std::lock_guard lock(writes);
        auto next = std::make_unique<Dispatch>(*current.load());
        f(*next);
        auto* old = current.exchange(next.release());
        while (readers.load() != 0) std::this_thread::yield();
        delete old;
    }
};
Registry registry;
std::atomic<std::uint64_t> ids{1};

class Producer {
    const pid_t owner = ::getpid();
    std::mutex lifecycle;
    unsigned instances{};
    std::unique_ptr<std::jthread> worker;
    std::atomic<bool> ready{};

    // Only the worker opens, replaces and closes sockets. Zero stops admission.
    std::atomic<std::uint64_t> generation{};
    std::atomic<unsigned> users{};
    std::uint64_t serial{}, process_ticks{}, bound_ino{};
    int fd{-1};

    void retire() noexcept {
        generation.store(0);
        while (users.load() != 0) std::this_thread::yield();
        if (fd >= 0) ::close(fd);
        fd = -1;
        bound_ino = 0;
    }

    void connect_once() noexcept {
        if (!process_ticks) process_ticks = process_start(owner);
        if (!process_ticks) return;
        const char* path = env_or_default_socket();
        fd = connect_producer(path);
        if (fd < 0) return;
        struct stat st{};
        if (!path || ::lstat(path, &st) || !S_ISSOCK(st.st_mode)) {
            ::close(fd);
            fd = -1;
            return;
        }
        bound_ino = static_cast<std::uint64_t>(st.st_ino);
        generation.store(++serial);
    }

    bool path_matches_bound() const noexcept {
        const char* path = env_or_default_socket();
        struct stat st{};
        return path && bound_ino && ::lstat(path, &st) == 0 && S_ISSOCK(st.st_mode)
            && static_cast<std::uint64_t>(st.st_ino) == bound_ino;
    }

    void run(std::stop_token stop) noexcept {
        connect_once();
        ready.store(true);
        ready.notify_one();
        try {
            std::mutex mutex;
            std::condition_variable_any timer;
            std::unique_lock lock(mutex);
            while (!stop.stop_requested()) {
                timer.wait_for(lock, stop, std::chrono::seconds(1), [] { return false; });
                if (stop.stop_requested()) break;
                // Caminho estável; o descritor ligado guarda o inode antigo após unlink+bind.
                if (generation.load() != 0 && path_matches_bound()) continue;
                retire();
                connect_once();
            }
        } catch (...) {} // A failed timer disables capture, never the application.
        retire();
    }

public:
    ~Producer() {
        // A fork child inherits the object but not the service thread.
        if (::getpid() != owner) (void)worker.release();
        else worker.reset(); // request_stop + join before destroying shared state
    }

    void setup() {
        if (::getpid() != owner) return;
        std::lock_guard lock(lifecycle);
        ++instances;
        if (worker) return;
        ready.store(false);
        worker = std::make_unique<std::jthread>([this](std::stop_token stop) { run(stop); });
        ready.wait(false); // Only instance creation waits for the initial attempt.
    }

    void release_instance() {
        if (::getpid() != owner) return;
        std::lock_guard lock(lifecycle);
        if (instances && --instances == 0) worker.reset();
    }

    std::uint64_t active_generation() const noexcept {
        const auto current = generation.load();
        return current && ::getpid() == owner ? current : 0;
    }

    bool send(std::uint64_t expected, Queue& stream, Present& msg) noexcept {
        // Sequential consistency orders entry and revalidation against retire().
        // A delayed driver return cannot use a recycled fd, even with the same number.
        ++users;
        bool sent = false;
        if (generation.load() == expected) {
            msg.pid = static_cast<std::uint32_t>(owner);
            msg.process_start = process_ticks;
            const auto previous = stream.published_generation.load(std::memory_order_relaxed);
            if (previous && previous != expected) msg.flags |= reconnect;
            sent = publish(fd, msg);
            if (sent) stream.published_generation.store(expected, std::memory_order_relaxed);
            else if (errno == ECONNREFUSED || errno == ENOTCONN || errno == EPIPE || errno == ENOENT
                     || errno == ECONNRESET || errno == EDESTADDRREQ)
                generation.store(0);
        }
        --users;
        return sent;
    }
} producer;

template<class T> void* key(T handle) { return handle ? *reinterpret_cast<void* const*>(handle) : nullptr; }
Instance find_instance(void* k) {
    Registry::Read r(registry);
    for (const auto& i : r->instances) if (i.key == k) return i;
    return {};
}
Device find_device(void* k) {
    Registry::Read r(registry);
    for (const auto& d : r->devices) if (d.key == k) return d;
    return {};
}
template<class T> T device_fn(VkDevice d, const char* name) {
    const auto entry = find_device(key(d));
    return entry.next ? reinterpret_cast<T>(entry.next(d, name)) : nullptr;
}
template<class T, class I> T* chain_link(const I* info, VkStructureType type) {
    for (auto* p = reinterpret_cast<const VkBaseInStructure*>(info->pNext); p; p = p->pNext) {
        if (p->sType == type) {
            auto* link = reinterpret_cast<const T*>(p);
            if (link->function == VK_LAYER_LINK_INFO) return const_cast<T*>(link);
        }
    }
    return nullptr;
}

ENTRY VkResult CALL create_instance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks* a,
                                    VkInstance* out) noexcept {
    auto* chain = chain_link<VkLayerInstanceCreateInfo>(info, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    const auto link = *chain->u.pLayerInfo;
    const auto next = reinterpret_cast<PFN_vkCreateInstance>(link.pfnNextGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    chain->u.pLayerInfo = link.pNext;
    const auto rc = next(info, a, out);
    if (rc != VK_SUCCESS) return rc;
    try {
        registry.change([&](Dispatch& d) {
            std::erase_if(d.instances, [&](auto& old) { return old.key == key(*out); });
            d.instances.push_back({key(*out), *out, link.pfnNextGetInstanceProcAddr,
                                   link.pfnNextGetPhysicalDeviceProcAddr, ids++});
        });
    } catch (...) {
        reinterpret_cast<PFN_vkDestroyInstance>(link.pfnNextGetInstanceProcAddr(*out, "vkDestroyInstance"))(*out, a);
        *out = VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    try { producer.setup(); } catch (...) {} // Capture is optional; dispatch is not.
    return rc;
}

ENTRY void CALL destroy_instance(VkInstance instance, const VkAllocationCallbacks* a) noexcept {
    const auto entry = find_instance(key(instance));
    if (!entry.next) return;
    const auto next = reinterpret_cast<PFN_vkDestroyInstance>(entry.next(instance, "vkDestroyInstance"));
    try {
        registry.change([&](Dispatch& d) { std::erase_if(d.instances, [&](auto& i) { return i.id == entry.id; }); });
    } catch (...) {} // Newest entries take precedence if an address is reused after OOM.
    next(instance, a);
    try { producer.release_instance(); } catch (...) {}
}

ENTRY VkResult CALL create_device(VkPhysicalDevice physical, const VkDeviceCreateInfo* info,
                                  const VkAllocationCallbacks* a, VkDevice* out) noexcept {
    const auto instance = find_instance(key(physical));
    auto* chain = chain_link<VkLayerDeviceCreateInfo>(info, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    if (!instance.handle || !chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    const auto link = *chain->u.pLayerInfo;
    const auto next = reinterpret_cast<PFN_vkCreateDevice>(link.pfnNextGetInstanceProcAddr(instance.handle, "vkCreateDevice"));
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    chain->u.pLayerInfo = link.pNext;
    const auto rc = next(physical, info, a, out);
    if (rc != VK_SUCCESS) return rc;
    try {
        registry.change([&](Dispatch& d) {
            std::erase_if(d.devices, [&](auto& old) { return old.key == key(*out); });
            d.devices.push_back({key(*out), *out, link.pfnNextGetDeviceProcAddr,
                reinterpret_cast<PFN_vkQueuePresentKHR>(link.pfnNextGetDeviceProcAddr(*out, "vkQueuePresentKHR")),
                instance.id, ids++});
        });
    } catch (...) {
        reinterpret_cast<PFN_vkDestroyDevice>(link.pfnNextGetDeviceProcAddr(*out, "vkDestroyDevice"))(*out, a);
        *out = VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return rc;
}

ENTRY void CALL destroy_device(VkDevice device, const VkAllocationCallbacks* a) noexcept {
    auto next = device_fn<PFN_vkDestroyDevice>(device, "vkDestroyDevice");
    if (!next) return;
    try {
        registry.change([&](Dispatch& d) {
            std::erase_if(d.queues, [&](auto& q) { return q->device == device; });
            std::erase_if(d.swaps, [&](auto& s) { return s.device == device; });
            std::erase_if(d.devices, [&](auto& e) { return e.handle == device; });
        });
    } catch (...) {}
    next(device, a);
}

void remember_queue(VkDevice d, VkQueue q) noexcept {
    if (!q) return;
    {
        Registry::Read view(registry);
        if (std::ranges::any_of(view->queues, [&](const auto& v) { return v->handle == q && v->device == d; })) return;
    }
    try {
        registry.change([&](Dispatch& e) {
            if (std::ranges::any_of(e.queues, [&](const auto& v) { return v->handle == q && v->device == d; })) return;
            auto queue = std::make_shared<Queue>();
            queue->handle = q;
            queue->device = d;
            queue->id = ids++;
            e.queues.push_back(std::move(queue));
        });
    } catch (...) {}
}
ENTRY void CALL get_queue(VkDevice d, std::uint32_t family, std::uint32_t index, VkQueue* out) noexcept {
    device_fn<PFN_vkGetDeviceQueue>(d, "vkGetDeviceQueue")(d, family, index, out);
    remember_queue(d, *out);
}
ENTRY void CALL get_queue2(VkDevice d, const VkDeviceQueueInfo2* info, VkQueue* out) noexcept {
    device_fn<PFN_vkGetDeviceQueue2>(d, "vkGetDeviceQueue2")(d, info, out);
    remember_queue(d, *out);
}
ENTRY VkResult CALL create_swap(VkDevice d, const VkSwapchainCreateInfoKHR* info,
                                const VkAllocationCallbacks* a, VkSwapchainKHR* out) noexcept {
    const auto rc = device_fn<PFN_vkCreateSwapchainKHR>(d, "vkCreateSwapchainKHR")(d, info, a, out);
    if (rc == VK_SUCCESS) try {
        registry.change([&](Dispatch& e) { e.swaps.push_back({d, *out, ids++}); });
    } catch (...) {}
    return rc;
}
ENTRY VkResult CALL create_shared_swaps(VkDevice d, std::uint32_t count, const VkSwapchainCreateInfoKHR* info,
                                        const VkAllocationCallbacks* a, VkSwapchainKHR* out) noexcept {
    const auto rc = device_fn<PFN_vkCreateSharedSwapchainsKHR>(d, "vkCreateSharedSwapchainsKHR")(d, count, info, a, out);
    if (rc == VK_SUCCESS) try {
        registry.change([&](Dispatch& e) {
            for (std::uint32_t i = 0; i < count; ++i) e.swaps.push_back({d, out[i], ids++});
        });
    } catch (...) {}
    return rc;
}
ENTRY void CALL destroy_swap(VkDevice d, VkSwapchainKHR s, const VkAllocationCallbacks* a) noexcept {
    const auto next = device_fn<PFN_vkDestroySwapchainKHR>(d, "vkDestroySwapchainKHR");
    try {
        registry.change([&](Dispatch& e) { std::erase_if(e.swaps, [&](auto& v) { return v.device == d && v.handle == s; }); });
    } catch (...) {}
    next(d, s, a);
}

ENTRY VkResult CALL present(VkQueue q, const VkPresentInfoKHR* info) noexcept {
    const auto generation = producer.active_generation();
    // Measure the full hook on roughly 1/64 calls per presenting thread.
    thread_local unsigned ticks{};
    const bool sample = generation && (++ticks % 64 == 1);
    const auto intercept_begin = sample ? monotonic_ns() : 0;
    const auto device = find_device(key(q));
    if (!device.present) return VK_ERROR_INITIALIZATION_FAILED;
    if (!generation) return device.present(q, info);
    Present msg;
    Queue* stream = nullptr; // Device destruction is externally synchronized with use of its queues.
    {
        Registry::Read r(registry);
        for (const auto& v : r->queues) if (v->handle == q && v->device == device.handle) { stream = v.get(); break; }
        if (stream) {
            msg.target_count = std::min<std::uint32_t>(info->swapchainCount, max_targets);
            if (msg.target_count != info->swapchainCount) msg.flags |= truncated;
            for (unsigned i = 0; i < msg.target_count; ++i) {
                for (auto it = r->swaps.rbegin(); it != r->swaps.rend(); ++it)
                    if (it->device == device.handle && it->handle == info->pSwapchains[i]) {
                        msg.targets[i].swapchain = it->id;
                        break;
                    }
                msg.targets[i].image = info->pImageIndices[i];
            }
        }
    }
    if (!stream) return device.present(q, info);
    msg.sequence = stream->seq.fetch_add(1, std::memory_order_relaxed) + 1;
    const auto before_clock = sample ? monotonic_ns() : 0;
    msg.enter_ns = monotonic_ns();
    const auto rc = device.present(q, info);
    msg.return_ns = monotonic_ns();
    msg.result = rc;
    msg.instance = device.instance;
    msg.device = device.id;
    msg.queue = stream->id;
    msg.dropped = stream->lost.load(std::memory_order_relaxed);
    if (info->pResults) msg.flags |= individual_results;
    for (unsigned i = 0; i < msg.target_count; ++i)
        msg.targets[i].result = info->pResults ? info->pResults[i] : rc;
    if (sample) {
        msg.flags |= timings_sampled;
        msg.clock_cost_ns = msg.enter_ns - before_clock;
        msg.previous_send_ns = stream->send_ns.load(std::memory_order_relaxed);
        msg.previous_intercept_ns = stream->intercept_ns.load(std::memory_order_relaxed);
    }
    const auto begin = sample ? monotonic_ns() : 0;
    if (!producer.send(generation, *stream, msg))
        stream->lost.fetch_add(1, std::memory_order_relaxed);
    if (sample) {
        const auto end = monotonic_ns();
        stream->send_ns.store(end - begin, std::memory_order_relaxed);
        stream->intercept_ns.store(msg.enter_ns - intercept_begin + end - msg.return_ns, std::memory_order_relaxed);
    }
    return rc;
}

ENTRY PFN_vkVoidFunction CALL gdpa(VkDevice d, const char* name) noexcept {
    if (!d || !name) return nullptr;
    const std::string_view n(name);
    if (n == "vkGetDeviceProcAddr") return reinterpret_cast<PFN_vkVoidFunction>(gdpa);
    const auto e = find_device(key(d));
    const auto next = e.next ? e.next(d, name) : nullptr;
    if (!next) return nullptr;
#define HOOK(vk, fn) if (n == #vk) return reinterpret_cast<PFN_vkVoidFunction>(fn)
    HOOK(vkDestroyDevice, destroy_device);
    HOOK(vkGetDeviceQueue, get_queue);
    HOOK(vkGetDeviceQueue2, get_queue2);
    HOOK(vkCreateSwapchainKHR, create_swap);
    HOOK(vkCreateSharedSwapchainsKHR, create_shared_swaps);
    HOOK(vkDestroySwapchainKHR, destroy_swap);
    HOOK(vkQueuePresentKHR, present);
    return next;
}

ENTRY PFN_vkVoidFunction CALL gipa(VkInstance i, const char* name) noexcept {
    if (!name) return nullptr;
    const std::string_view n(name);
    HOOK(vkGetInstanceProcAddr, gipa);
    HOOK(vkCreateInstance, create_instance);
    if (!i) return nullptr;
    const auto e = find_instance(key(i));
    const auto next = e.next ? e.next(i, name) : nullptr;
    if (!next) return nullptr;
    HOOK(vkGetDeviceProcAddr, gdpa);
    HOOK(vkDestroyInstance, destroy_instance);
    HOOK(vkCreateDevice, create_device);
    HOOK(vkDestroyDevice, destroy_device);
    HOOK(vkGetDeviceQueue, get_queue);
    HOOK(vkGetDeviceQueue2, get_queue2);
    HOOK(vkCreateSwapchainKHR, create_swap);
    HOOK(vkCreateSharedSwapchainsKHR, create_shared_swaps);
    HOOK(vkDestroySwapchainKHR, destroy_swap);
    HOOK(vkQueuePresentKHR, present);
#undef HOOK
    return next;
}

ENTRY PFN_vkVoidFunction CALL physical_gpa(VkInstance i, const char* name) noexcept {
    const auto e = find_instance(key(i));
    return e.physical ? e.physical(i, name) : nullptr;
}
}

extern "C" EXPORT ENTRY VkResult CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* api) {
    if (!api || api->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT || api->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    api->loaderLayerInterfaceVersion = 2;
    api->pfnGetInstanceProcAddr = gipa;
    api->pfnGetDeviceProcAddr = gdpa;
    api->pfnGetPhysicalDeviceProcAddr = physical_gpa;
    return VK_SUCCESS;
}
