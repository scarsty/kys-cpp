#pragma once
#include "Cifa.h"
#include "UiTask.h"

// Cifa's public host ABI is synchronous. Keep only the interpreter stack
// suspended while its host call awaits an ordinary UI task on the SDL thread.
class CifaWorkflow
{
public:
    static UiTask<void> run(cifa::Cifa& interpreter, const std::string& content);
    template <class T>
    static T wait(UiTask<T> operation)
    {
        auto result = await(box(std::move(operation)));
        if constexpr (!std::is_void_v<T>) { return static_cast<T>(result); }
    }

private:
    template <class T>
    static UiTask<cifa::Object> box(UiTask<T> operation)
    {
        if constexpr (std::is_void_v<T>)
        {
            co_await std::move(operation);
            co_return cifa::Object{};
        }
        else { co_return cifa::Object(co_await std::move(operation)); }
    }

    static cifa::Object await(UiTask<cifa::Object> operation);
};
