#include "CifaWorkflow.h"
#include "UiLoop.h"
#include "UiActions.h"
#include <memory>
#include <boost/cobalt/race.hpp>
#include <stdexcept>

namespace
{
UiTask<void> waitForShutdown(UiInput<bool>& stop, bool& completed)
{
    co_await boost::cobalt::left_race(stop.wait(), UiLoop::current().delay(std::chrono::hours(1)));
    completed = true;
}

void testShutdown(bool beforeFirstFrame)
{
    UiLoop loop;
    UiInput<bool> stop;
    bool completed = false;
    loop.start(waitForShutdown(stop, completed));
    if (!beforeFirstFrame) loop.iterate();
    boost::asio::post(loop.executor(), [&] { stop.offer(true); });
    loop.finish();
    if (!completed || loop.iterate()) throw std::runtime_error("shutdown failed to retire the active timer");
}

void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

void testScreenActions()
{
    UiLoop loop;
    UiActionScope scope, nested;
    std::uint64_t generation = 1;
    int steps = 0;
    bool released = false;
    loop.start(scope.run(boost::cobalt::noop{}, generation));
    require(loop.poll() && scope.ready(), "screen did not become interactive");

    UiActions stale;
    stale.add([&]() -> UiTask<void> { ++steps; co_return; });
    scope.dispatch(std::move(stale), generation++);
    require(loop.poll() && !steps && scope.ready(), "stale input reached a new owner");

    UiActions actions;
    actions.add([&]() -> UiTask<void> {
        ++steps;
        ++generation;
        co_await nested.run(boost::cobalt::noop{}, generation);
        ++generation;
        ++steps;
    });
    actions.add([&]() -> UiTask<void> { ++steps; co_return; });
    scope.dispatch(std::move(actions), generation);
    require(steps == 0 && !scope.ready(), "action ran during input traversal");
    require(loop.poll() && steps == 1 && nested.ready(), "nested screen did not take focus");
    nested.close();
    require(loop.poll() && scope.ready() && steps == 3, "parent did not consume the child's result");

    auto lifetime = std::make_shared<int>(4);
    std::weak_ptr<int> observer = lifetime;
    UiActions suspended;
    suspended.add([&, lifetime]() -> UiTask<void> {
        UiScopeExit unwind([&] { released = !observer.expired(); });
        UiActionScope dialog;
        co_await dialog.run(boost::cobalt::noop{}, generation);
        steps = 99;
    });
    suspended.add([&]() -> UiTask<void> { steps = 100; co_return; });
    lifetime.reset();
    scope.dispatch(std::move(suspended), generation);
    require(loop.poll() && !scope.ready(), "suspended action accepted a second input");
    scope.close();
    require(!loop.poll() && released && observer.expired() && steps == 3,
        "screen teardown did not join its dialog and release captures in order");
}

void testFrameSignals()
{
    UiLoop loop;
    int draws = 0, ticks = 0;
    auto display = [&]() -> UiTask<void> {
        while (draws < 4) { co_await loop.nextDisplayFrame(); ++draws; }
    };
    auto update = [&]() -> UiTask<void> {
        for (;;) { co_await loop.nextAnimationTick(); ++ticks; }
    };
    auto run = [&]() -> UiTask<void> { co_await boost::cobalt::left_race(display(), update()); };
    loop.start(run());
    require(loop.poll() && draws == 0 && ticks == 0, "poll advanced the game clock");
    auto now = std::chrono::steady_clock::now();
    require(loop.iterate(now) && loop.iterate(now) && loop.iterate(now), "display stopped early");
    require(draws == 3 && ticks == 1, "extra display requests advanced simulation");
    require(!loop.iterate(now + UiLoop::AnimationInterval), "unfinished display task");
    require(draws == 4 && ticks == 2 && ticks == loop.animationFrame(),
        "display and animation observers received the wrong clock");
}

struct Fixture
{
    UiLoop loop;
    cifa::Cifa script;
    UiInput<bool> cancel;
    int visits{}, result{};
    bool unwound{};

    Fixture()
    {
        script.register_function("frame", [this](cifa::ObjectVector&) -> cifa::Object
        {
            return cifa::Object(CifaWorkflow::wait(frameNumber()));
        });
        script.register_function("pause", [this](cifa::ObjectVector&) -> cifa::Object
        {
            CifaWorkflow::wait(frame());
            return {};
        });
        script.register_function("nested", [this](cifa::ObjectVector&) -> cifa::Object
        {
            CifaWorkflow::wait(CifaWorkflow::run(script, "record(frame());"));
            return cifa::Object(result);
        });
        script.register_function("record", [this](cifa::ObjectVector& args) -> cifa::Object
        {
            result = int(args.at(0));
            return {};
        });
    }

    UiTask<void> frame()
    {
        ++visits;
        UiScopeExit cleanup([this] { unwound = true; });
        co_await loop.nextDisplayFrame();
    }

    UiTask<int> frameNumber()
    {
        co_await frame();
        co_return visits;
    }

    UiTask<void> scenario()
    {
        co_await CifaWorkflow::run(script, "record(frame() + nested());");
        if (script.has_error() || script.has_runtime_error() || visits != 2 || result != 3)
            throw std::runtime_error("nested script did not resume with its host results");

        unwound = false;
        co_await boost::cobalt::left_race(cancel.wait(), CifaWorkflow::run(script,
            R"(run_string("pause(); record(98);"); record(99);)"));
        if (!unwound || result != 3 || visits != 3)
            throw std::runtime_error("cancelled script continued or leaked its suspended frame");
        co_await CifaWorkflow::run(script, "record(frame());");
        if (result != 4) throw std::runtime_error("interpreter did not recover after cancellation");
    }
};
}

int main()
{
    testScreenActions();
    testFrameSignals();
    testShutdown(true);
    testShutdown(false);
    Fixture test;
    test.loop.start(test.scenario());
    for (int frame = 0; frame < 20; ++frame)
    {
        if (test.visits == 3) test.cancel.offer(true);
        if (!test.loop.iterate()) return 0;
    }
    throw std::runtime_error("workflow stalled");
}
