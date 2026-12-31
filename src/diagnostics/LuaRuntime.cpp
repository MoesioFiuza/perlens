
#include "LuaRuntime.hpp"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <cstdlib>
#include <cstring>

namespace perflens::diagnostics {
namespace {

void remove_global(lua_State* L, const char* name) {
    lua_pushnil(L);
    lua_setglobal(L, name);
}

} // namespace

void* LuaRuntime::allocator(void* ud, void* ptr, std::size_t osize, std::size_t nsize) {
    auto* alloc = static_cast<LuaAllocState*>(ud);
    const std::size_t old = ptr == nullptr ? 0 : osize;
    if (nsize == 0) {
        if (alloc->used >= old) {
            alloc->used -= old;
        } else {
            alloc->used = 0;
        }
        std::free(ptr);
        return nullptr;
    }
    const std::size_t next_used = alloc->used - (alloc->used >= old ? old : alloc->used) + nsize;
    if (next_used > alloc->cap) {
        alloc->exhausted = true;
        return nullptr;
    }
    void* next = std::realloc(ptr, nsize);
    if (next == nullptr) {
        alloc->exhausted = true;
        return nullptr;
    }
    alloc->used = next_used;
    return next;
}

void LuaRuntime::instruction_hook(lua_State* L, lua_Debug*) {
    lua_getfield(L, LUA_REGISTRYINDEX, "perflens.runtime");
    auto* self = static_cast<LuaRuntime*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    if (self == nullptr) {
        luaL_error(L, "orçamento Lua esgotado");
        return;
    }
    self->instructions_ += 100;
    if (self->instructions_ >= self->limits_.instruction_budget || self->alloc_.exhausted) {
        self->interrupted_ = true;
        luaL_error(L, "orçamento de instruções Lua esgotado");
    }
}

LuaRuntime::LuaRuntime(LuaLimits limits)
    : limits_(limits) {
    alloc_.cap = limits_.memory_bytes;
    state_ = lua_newstate(allocator, &alloc_);
    if (state_ == nullptr) {
        last_error_ = "falha a criar estado Lua";
        return;
    }
    lua_pushlightuserdata(state_, this);
    lua_setfield(state_, LUA_REGISTRYINDEX, "perflens.runtime");
    install_sandbox();
    lua_sethook(state_, instruction_hook, LUA_MASKCOUNT, 100);
}

LuaRuntime::~LuaRuntime() {
    if (state_ != nullptr) {
        lua_close(state_);
    }
}

void LuaRuntime::install_sandbox() {
    luaL_requiref(state_, LUA_GNAME, luaopen_base, 1);
    lua_pop(state_, 1);
    luaL_requiref(state_, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(state_, 1);
    luaL_requiref(state_, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(state_, 1);
    luaL_requiref(state_, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(state_, 1);

    const char* banned[] = {
        "dofile", "loadfile", "load", "require", "collectgarbage", "print",
        "os", "io", "package", "debug", "coroutine", "rawset", "setmetatable",
        "getmetatable", "rawequal", "rawget", "rawlen", nullptr};
    for (int i = 0; banned[i] != nullptr; ++i) {
        remove_global(state_, banned[i]);
    }
}

void LuaRuntime::reset_budget() {
    instructions_ = 0;
    interrupted_ = false;
    alloc_.exhausted = false;
}

bool LuaRuntime::load_source(std::string_view name, std::string_view source) {
    last_error_.clear();
    if (state_ == nullptr) {
        last_error_ = "estado Lua inválido";
        return false;
    }
    if (source.size() >= 4 && source[0] == '\x1b') {
        last_error_ = "bytecode Lua recusado";
        return false;
    }
    const std::string chunk = "@" + std::string(name);
    const int rc = luaL_loadbufferx(state_, source.data(), source.size(), chunk.c_str(), "t");
    if (rc != LUA_OK) {
        last_error_ = lua_tostring(state_, -1) ? lua_tostring(state_, -1) : "erro a carregar Lua";
        lua_pop(state_, 1);
        return false;
    }
    return pcall(0, 1);
}

bool LuaRuntime::pcall(int nargs, int nresults) {
    last_error_.clear();
    reset_budget();
    const int rc = lua_pcall(state_, nargs, nresults, 0);
    if (rc != LUA_OK) {
        last_error_ = lua_tostring(state_, -1) ? lua_tostring(state_, -1) : "erro Lua";
        lua_pop(state_, 1);
        lua_gc(state_, LUA_GCCOLLECT, 0);
        return false;
    }
    lua_gc(state_, LUA_GCCOLLECT, 0);
    return true;
}

} // namespace perflens::diagnostics
