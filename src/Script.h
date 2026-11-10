#pragma once
#include "UiFlow.h"
#include "UiLua.h"
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
// WASM/Android stub: no Lua scripting
#include <string>

class Script
{
public:
    Script() { }

    ~Script() { }

    static Script* getInstance()
    {
        static Script s;
        return &s;
    }

    [[nodiscard]] UiTask<int> runScript(UiFlow& ui, std::string filename)
    {
        co_return 0;
    }

    [[nodiscard]] UiTask<int> runScriptString(UiFlow& ui, std::string content)
    {
        co_return 0;
    }

    int registerEventFunctions() { return 0; }
};
#else    // !__EMSCRIPTEN__ && !__ANDROID__
#include "FunctionTrait.h"
#ifdef _WIN32
#include "lua.hpp"
#else
#include "lua5.4/lua.hpp"
#endif
#include <array>
#include <string>
#include <type_traits>

class Script
{
public:
    Script();
    ~Script();

    lua_State* lua_state_ = nullptr;

    static Script* getInstance()
    {
        static Script s;
        return &s;
    }

    [[nodiscard]] UiTask<int> runScript(UiFlow& ui, std::string filename);

    [[nodiscard]] UiTask<int> runScriptString(UiFlow& ui, std::string content);

    int registerEventFunctions();

    template <typename F, typename C, std::size_t... I, std::size_t N>
    static auto runner_impl(UiFlow& ui, F f, C* c, const std::array<int, N>& e, std::index_sequence<I...>)
    {
        return invokeUiInstruction(ui, f, c, e[I]...);
    }

    template <typename F, typename C, std::size_t N>
    [[nodiscard]] static UiTask<int> awaitInstruction(UiFlow& ui, F f, C* c, std::array<int, N> args, lua_State* L)
    {
        using Result = decltype(runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ }));
        if constexpr (std::is_same_v<Result, UiTask<bool>>)
        {
            lua_pushboolean(L, co_await runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ }));
            co_return 1;
        }
        else
        {
            co_await runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ });
            co_return 0;
        }
    }

    template <typename F, typename C, std::size_t N>
    static int runner(F f, C* c, const std::array<int, N>& args, lua_State* L)
    {
        auto& ui = UiLua::flow(L);
        using Result = decltype(runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ }));
        if constexpr (std::is_same_v<Result, void>)
        {
            runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ });
            return 0;
        }
        else if constexpr (std::is_same_v<Result, bool>)
        {
            lua_pushboolean(L, runner_impl(ui, f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{ }));
            return 1;
        }
        else
        {
            UiLua::queue(L, awaitInstruction(ui, f, c, args, L));
            return UiLua::yield(L);
        }
    }
};
#endif
