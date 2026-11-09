#include "UiLua.h"

#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
#include <cassert>
#include <optional>
#include <stdexcept>

namespace UiLua
{
namespace
{
struct PendingOperation
{
    UiFlow* flow{ };
    std::optional<UiTask<int>> task;
    int resultCount{ };
};

PendingOperation& pending(lua_State* thread)
{
    auto* operation = *static_cast<PendingOperation**>(lua_getextraspace(thread));
    assert(operation);
    return *operation;
}
}    //namespace

UiTask<int> run(UiFlow& ui, lua_State* main, std::string content)
{
    auto* thread = lua_newthread(main);
    const int reference = luaL_ref(main, LUA_REGISTRYINDEX);
    PendingOperation operation;
    operation.flow = &ui;
    UiScopeExit release([&]
                        {
                            lua_closethread(thread, main);
                            luaL_unref(main, LUA_REGISTRYINDEX, reference);
                        });
    *static_cast<PendingOperation**>(lua_getextraspace(thread)) = &operation;
    int status = luaL_loadbuffer(thread, content.data(), content.size(), "code");
    int resultCount{ };
    if (status == LUA_OK)
    {
        status = lua_resume(thread, main, 0, &resultCount);
    }
    while (status == LUA_YIELD)
    {
        if (!operation.task)
        {
            throw std::logic_error("Lua yielded without a UI operation");
        }
        auto task = std::move(*operation.task);
        operation.task.reset();
        operation.resultCount = co_await std::move(task);
        status = lua_resume(thread, main, operation.resultCount, &resultCount);
    }
    // 錯誤訊息交給呼叫端處理；主 Lua 堆疊不保留腳本結果。
    if (status != LUA_OK)
    {
        lua_pushstring(main, lua_tostring(thread, -1));
    }
    co_return status;
}

void queue(lua_State* thread, UiTask<int> task)
{
    auto& operation = pending(thread);
    assert(!operation.task);
    operation.task.emplace(std::move(task));
}

UiFlow& flow(lua_State* thread)
{
    return *pending(thread).flow;
}

int yield(lua_State* thread)
{
    return lua_yieldk(thread, 0, 0, [](lua_State* resumed, int, lua_KContext)
                      {
                          return pending(resumed).resultCount;
                      });
}
}    //namespace UiLua
#endif
