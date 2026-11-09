#pragma once

#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
#include "UiTask.h"
#ifdef _WIN32
#include <lua.hpp>
#else
#include <lua5.4/lua.hpp>
#endif
#include <string>

namespace UiLua
{
// 每次腳本呼叫保留獨立 Lua 執行緒，介面等待完成後再恢復腳本。
[[nodiscard]] UiTask<int> run(UiFlow& ui, lua_State* main, std::string content);
UiFlow& flow(lua_State* thread);
void queue(lua_State* thread, UiTask<int> operation);
// 呼叫前必須先結束持有 C++ 區域物件的作用域，避免 Lua longjmp 略過解構。
int yield(lua_State* thread);
}    //namespace UiLua
#endif
