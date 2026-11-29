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
struct HostCallAborted {};

struct Invocation
{
    cifa::Cifa& interpreter;
    const std::string& content;
    std::optional<UiTask<cifa::Object>> pending;
    cifa::Object result;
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
        catch (const HostCallAborted&) {} // The caller retains the original host exception.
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
        catch (...) { invocation.failure = std::current_exception(); }
        invocation.resume();
    }
    if (invocation.failure) { std::rethrow_exception(invocation.failure); }
}

cifa::Object CifaWorkflow::await(UiTask<cifa::Object> operation)
{
    assert(currentScript);
    auto& invocation = *currentScript;
    invocation.pending.emplace(std::move(operation));
    invocation.yield();
    // Unwind every interpreter context on this fiber, including run_string/run_file.
    if (invocation.failure) { throw HostCallAborted{}; }
    return std::exchange(invocation.result, cifa::Object{});
}
