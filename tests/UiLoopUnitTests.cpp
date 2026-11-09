#include "UiLoop.h"
#include "UiFlow.h"
#include "UiLua.h"
#include "Script.h"

#include <asio/system_error.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <thread>

using namespace std::chrono_literals;

TEST_CASE("UI tasks compose on the main executor while frames continue", "[ui][coroutine]")
{
    int frames{ };
    int polls{ };
    const auto thread = std::this_thread::get_id();
    UiLoop loop([&]
                {
                    ++frames;
                },
                [&]
                {
                    ++polls;
                },
                1ms);
    std::vector<int> sequence;
    auto child = [&]() -> UiTask<int>
    {
        CHECK(std::this_thread::get_id() == thread);
        CHECK(&UiLoop::current() == &loop);
        sequence.push_back(1);
        co_await loop.nextFrame();
        sequence.push_back(2);
        co_return 42;
    };
    auto flow = [&]() -> UiTask<int>
    {
        const int value = co_await child();
        sequence.push_back(3);
        const int before = frames;
        co_await loop.delay(12ms);
        CHECK(frames > before);
        CHECK(std::this_thread::get_id() == thread);
        co_return value;
    };
    CHECK(loop.run(flow()) == 42);
    CHECK(sequence == std::vector<int>{ 1, 2, 3 });
    CHECK(polls >= frames);
}

TEST_CASE("UI frame waits resume on distinct frames", "[ui][coroutine]")
{
    int frames{ };
    UiLoop loop([&]
                {
                    ++frames;
                },
                { }, 1ms);
    auto flow = [&]() -> UiTask<void>
    {
        for (int i = 0; i < 5; ++i)
        {
            const int before = frames;
            co_await loop.nextFrame();
            CHECK(frames > before);
        }
    };
    loop.run(flow());
    CHECK(frames == 5);
}

TEST_CASE("UI cancellation unwinds suspended child scopes", "[ui][coroutine]")
{
    bool frameWait{ };
    SECTION("frame wait")
    {
        frameWait = true;
    }
    SECTION("timer wait")
    {
    }
    int frames{ };
    bool destroyed{ };
    bool completed{ };
    UiLoop* active{ };
    UiLoop loop([&]
                {
                    if (++frames == 2)
                    {
                        active->cancel();
                    }
                },
                { }, 1ms);
    active = &loop;
    auto child = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup([&]
                            {
                                destroyed = true;
                            });
        if (frameWait)
        {
            for (;;)
            {
                co_await loop.nextFrame();
            }
        }
        else
        {
            co_await loop.delay(1h);
        }
        completed = true;
    };
    auto flow = [&]() -> UiTask<void>
    {
        co_await child();
    };
    REQUIRE_THROWS_AS(loop.run(flow()), asio::system_error);
    CHECK(destroyed);
    CHECK_FALSE(completed);
    auto reuse = []() -> UiTask<int>
    {
        co_return 7;
    };
    CHECK(loop.run(reuse()) == 7);
}

TEST_CASE("UI rejects nested pumps and propagates task exceptions", "[ui][coroutine]")
{
    UiLoop loop([]
                {
                },
                { }, 1ms);
    auto immediate = []() -> UiTask<void>
    {
        co_return;
    };
    auto nested = [&]() -> UiTask<void>
    {
        UiLoop other([]
                     {
                     });
        CHECK_THROWS_AS(other.run(immediate()), std::logic_error);
        co_await loop.nextFrame();
        throw std::runtime_error("task failed");
    };
    CHECK_THROWS_WITH(loop.run(nested()), "task failed");
    loop.run(immediate());
}

TEST_CASE("Frame failures cancel and destroy the suspended UI flow", "[ui][coroutine]")
{
    bool destroyed{ };
    UiLoop loop([]
                {
                    throw std::runtime_error("frame failed");
                });
    auto flow = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup([&]
                            {
                                destroyed = true;
                            });
        co_await loop.nextFrame();
    };
    CHECK_THROWS_WITH(loop.run(flow()), "frame failed");
    CHECK(destroyed);
}

#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
namespace
{
UiTask<int> resumeLuaValue(lua_State* thread, int value)
{
    co_await UiLoop::current().nextFrame();
    lua_pushinteger(thread, value);
    co_return 1;
}

int luaWait(lua_State* thread)
{
    const int value = static_cast<int>(lua_tointeger(thread, 1));
    UiLua::queue(thread, resumeLuaValue(thread, value));
    return UiLua::yield(thread);
}

UiTask<int> nestedLua(lua_State* thread)
{
    const int status = co_await UiLua::run(UiLua::flow(thread), thread, "inner = wait(9)");
    CHECK(status == LUA_OK);
    co_return 0;
}

int luaNested(lua_State* thread)
{
    UiLua::queue(thread, nestedLua(thread));
    return UiLua::yield(thread);
}
}    //namespace

TEST_CASE("Lua resumes UI operations with their results and supports nested scripts", "[ui][coroutine][lua]")
{
    UiSession session(UiSession::Driver{ });
    UiFlow ui(session);
    auto* lua = luaL_newstate();
    UiScopeExit close([&]
                      {
                          lua_close(lua);
                      });
    lua_register(lua, "wait", luaWait);
    lua_register(lua, "nested", luaNested);
    UiLoop loop([]
                {
                },
                { }, 1ms);
    CHECK(loop.run(UiLua::run(ui, lua, "first = wait(4); nested(); result = first + wait(inner)")) == LUA_OK);
    lua_getglobal(lua, "result");
    CHECK(lua_tointeger(lua, -1) == 13);
    lua_pop(lua, 1);
    CHECK(lua_gettop(lua) == 0);
    CHECK(loop.run(UiLua::run(ui, lua, "this is invalid Lua")) == LUA_ERRSYNTAX);
    CHECK(lua_gettop(lua) == 1);
    lua_pop(lua, 1);
    CHECK(loop.run(UiLua::run(ui, lua, "wait(1); missing_function()")) == LUA_ERRRUN);
    CHECK(lua_gettop(lua) == 1);
    lua_pop(lua, 1);
    CHECK(loop.run(UiLua::run(ui, lua, "result = wait(6)")) == LUA_OK);
    CHECK(lua_gettop(lua) == 0);
}

TEST_CASE("Lua instruction bindings await void and boolean results", "[ui][coroutine][lua]")
{
    struct Instructions
    {
        int value{ };
        UiTask<void> add(int amount)
        {
            co_await UiLoop::current().nextFrame();
            value += amount;
        }
        UiTask<bool> ask(int expected)
        {
            co_await UiLoop::current().nextFrame();
            co_return value == expected;
        }
        bool check(int expected)
        {
            return value == expected;
        }
    } instructions;
    UiSession session(UiSession::Driver{ });
    UiFlow ui(session);
    auto* lua = luaL_newstate();
    UiScopeExit close([&]
                      {
                          lua_close(lua);
                      });
    auto bind = [&](const char* name, lua_CFunction function)
    {
        lua_pushlightuserdata(lua, &instructions);
        lua_pushcclosure(lua, function, 1);
        lua_setglobal(lua, name);
    };
    bind("add", [](lua_State* thread)
         {
             auto* target = static_cast<Instructions*>(lua_touserdata(thread, lua_upvalueindex(1)));
             std::array<int, 1> args{ static_cast<int>(lua_tointeger(thread, 1)) };
             return Script::runner(&Instructions::add, target, args, thread);
         });
    bind("ask", [](lua_State* thread)
         {
             auto* target = static_cast<Instructions*>(lua_touserdata(thread, lua_upvalueindex(1)));
             std::array<int, 1> args{ static_cast<int>(lua_tointeger(thread, 1)) };
             return Script::runner(&Instructions::ask, target, args, thread);
         });
    bind("check", [](lua_State* thread)
         {
             auto* target = static_cast<Instructions*>(lua_touserdata(thread, lua_upvalueindex(1)));
             std::array<int, 1> args{ static_cast<int>(lua_tointeger(thread, 1)) };
             return Script::runner(&Instructions::check, target, args, thread);
         });
    UiLoop loop([]
                {
                },
                { }, 1ms);
    CHECK(loop.run(UiLua::run(ui, lua, "add(5); result = ask(5) and not ask(7) and check(5)")) == LUA_OK);
    CHECK(instructions.value == 5);
    lua_getglobal(lua, "result");
    CHECK(lua_toboolean(lua, -1));
}

TEST_CASE("Cancelling Lua waiting on UI releases its suspended scope", "[ui][coroutine][lua]")
{
    UiSession session(UiSession::Driver{ });
    UiFlow ui(session);
    auto* lua = luaL_newstate();
    UiScopeExit close([&]
                      {
                          lua_close(lua);
                      });
    luaL_openlibs(lua);
    lua_register(lua, "wait", luaWait);
    UiLoop* active{ };
    UiLoop loop([&]
                {
                    active->cancel();
                },
                { }, 1ms);
    active = &loop;
    CHECK_THROWS_AS(loop.run(UiLua::run(ui, lua,
                                        "local guard <close> = setmetatable({}, {__close = function() closed = true end}); "
                                        "wait(5); completed = true")),
                    asio::system_error);
    lua_getglobal(lua, "completed");
    CHECK(lua_isnil(lua, -1));
    lua_pop(lua, 1);
    lua_getglobal(lua, "closed");
    CHECK(lua_toboolean(lua, -1));
    lua_pop(lua, 1);
    CHECK(lua_gettop(lua) == 0);
}
#endif
