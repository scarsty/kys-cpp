#include "CifaWorkflow.h"
#include "UiLoop.h"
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
    UiLoop loop{[] {}};
    UiInput<bool> stop;
    bool completed = false;
    loop.start(waitForShutdown(stop, completed));
    if (!beforeFirstFrame) loop.iterate();
    boost::asio::post(loop.executor(), [&] { stop.offer(true); });
    loop.finish();
    if (!completed || loop.iterate()) throw std::runtime_error("shutdown failed to retire the active timer");
}

struct Fixture
{
    UiLoop loop{[] {}};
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
