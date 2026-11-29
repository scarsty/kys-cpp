#include "CifaWorkflow.h"
#include <cassert>
#include <exception>
#include <optional>
#ifdef __EMSCRIPTEN__
#include <emscripten/fiber.h>
#else
#include <boost/context/fiber.hpp>
#endif

namespace
{
struct Invocation;
thread_local Invocation* currentScript{};

struct Invocation
{
    cifa::Cifa& interpreter;
    const std::string& content;
    std::optional<UiTask<cifa::Object>> pending;
    cifa::Object result;
    bool stopping{};
    std::exception_ptr failure;
#ifdef __EMSCRIPTEN__
    emscripten_fiber_t caller{}, script{};
    std::vector<char> stack, callerAsync, scriptAsync;
#else
    boost::context::fiber caller, script;
#endif

    Invocation(cifa::Cifa& interpreter, const std::string& content) :
        interpreter(interpreter), content(content)
    {
#ifdef __EMSCRIPTEN__
        stack.resize(1024 * 1024);
        callerAsync.resize(256 * 1024);
        scriptAsync.resize(256 * 1024);
        emscripten_fiber_init_from_current_context(&caller, callerAsync.data(), callerAsync.size());
        emscripten_fiber_init(&script, [](void* data)
        {
            auto& invocation = *static_cast<Invocation*>(data);
            invocation.execute();
            invocation.yield();
        }, this, stack.data(), stack.size(), scriptAsync.data(), scriptAsync.size());
#else
        script = boost::context::fiber(std::allocator_arg, boost::context::fixedsize_stack(1024 * 1024),
            [this](boost::context::fiber&& parent)
            {
                caller = std::move(parent);
                execute();
                return std::move(caller);
            });
#endif
    }

    void execute()
    {
        try { interpreter.run_script(content); }
        catch (const std::exception&) { failure = std::current_exception(); }
    }

    void resume()
    {
        auto* previous = std::exchange(currentScript, this);
#ifdef __EMSCRIPTEN__
        emscripten_fiber_swap(&caller, &script);
#else
        script = std::move(script).resume();
#endif
        currentScript = previous;
    }

    void yield()
    {
#ifdef __EMSCRIPTEN__
        emscripten_fiber_swap(&script, &caller);
#else
        caller = std::move(caller).resume();
#endif
    }
};
}

UiTask<void> CifaWorkflow::run(cifa::Cifa& interpreter, const std::string& content)
{
    Invocation invocation(interpreter, content);
    invocation.resume();
    while (invocation.pending)
    {
        auto operation = std::move(*invocation.pending);
        invocation.pending.reset();
        try { invocation.result = co_await std::move(operation); }
        catch (...)
        {
            // Let Cifa leave its execution context and destroy its locals before
            // propagating cancellation or the host error to the calling scene.
            invocation.stopping = true;
            interpreter.request_exit();
            invocation.resume();
            throw;
        }
        invocation.resume();
    }
    if (invocation.failure) { std::rethrow_exception(invocation.failure); }
}

cifa::Object CifaWorkflow::await(UiTask<cifa::Object> operation)
{
    assert(currentScript);
    auto& invocation = *currentScript;
    if (invocation.stopping) { return {}; }
    invocation.pending.emplace(std::move(operation));
    invocation.yield();
    return std::exchange(invocation.result, cifa::Object{});
}
