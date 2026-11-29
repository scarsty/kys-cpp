#pragma once
#include "FunctionTrait.h"
#include "CifaWorkflow.h"
#include <array>
#include <string>
#include <type_traits>

class ScriptCifa
{
public:
    ScriptCifa();
    ~ScriptCifa() = default;

    cifa::Cifa cifa_;

    static ScriptCifa* getInstance()
    {
        static ScriptCifa s;
        return &s;
    }

    UiTask<int> runScript(const std::string& filename);

    UiTask<int> runScriptString(const std::string& content);

    int registerEventFunctions();

    template <typename F, typename C, std::size_t... I>
    static auto runner_impl(F f, C* c, const cifa::ObjectVector& args, std::index_sequence<I...>)
    {
        return (c->*f)((I < args.size() ? int(args[I]) : -1)...);
    }

    template <typename F, typename C>
    static cifa::Object runner(F f, C* c, const cifa::ObjectVector& args)
    {
        auto invoke = [&] { return runner_impl(f, c, args, std::make_index_sequence<arg_counter<F, C>::value>{}); };
        using Result = decltype(invoke());
        if constexpr (std::is_void_v<Result>) { invoke(); return {}; }
        else if constexpr (std::is_same_v<Result, bool>) { return cifa::Object(invoke()); }
        else if constexpr (std::is_same_v<Result, UiTask<void>>) { CifaWorkflow::wait(invoke()); return {}; }
        else { return cifa::Object(CifaWorkflow::wait(invoke())); }
    }
};
