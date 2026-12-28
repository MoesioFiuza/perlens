#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;
struct lua_Debug;

namespace perflens::diagnostics {

struct LuaLimits {
    std::size_t memory_bytes{2 * 1024 * 1024};
    int instruction_budget{50'000};
    std::size_t max_string{2048};
};

struct LuaAllocState {
    std::size_t used{0};
    std::size_t cap{2 * 1024 * 1024};
    bool exhausted{false};
};

class LuaRuntime {
public:
    explicit LuaRuntime(LuaLimits limits = {});
    LuaRuntime(const LuaRuntime&) = delete;
    LuaRuntime& operator=(const LuaRuntime&) = delete;
    ~LuaRuntime();

    [[nodiscard]] bool valid() const noexcept { return state_ != nullptr; }
    [[nodiscard]] lua_State* state() const noexcept { return state_; }
    [[nodiscard]] std::size_t memory_used() const noexcept { return alloc_.used; }
    [[nodiscard]] int instructions() const noexcept { return instructions_; }
    [[nodiscard]] bool interrupted() const noexcept { return interrupted_; }
    [[nodiscard]] const std::string& last_error() const { return last_error_; }

    void reset_budget();
    [[nodiscard]] bool load_source(std::string_view name, std::string_view source);
    [[nodiscard]] bool pcall(int nargs, int nresults);

private:
    static void* allocator(void* ud, void* ptr, std::size_t osize, std::size_t nsize);
    static void instruction_hook(lua_State* L, lua_Debug* ar);
    void install_sandbox();

    LuaLimits limits_{};
    LuaAllocState alloc_{};
    lua_State* state_{nullptr};
    int instructions_{0};
    bool interrupted_{false};
    std::string last_error_;
};

} // namespace perflens::diagnostics
