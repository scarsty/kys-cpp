#include "UiFlow.h"
#include "UiLoop.h"
#include "UiTestDriver.h"

#include <boost/cobalt/race.hpp>
#include <boost/system/system_error.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <thread>

using namespace std::chrono_literals;

TEST_CASE("UI tasks compose on the main executor while frames continue", "[ui][coroutine]")
{
    int frames{ };
    const auto thread = std::this_thread::get_id();
    UiLoop loop([&]
        {
            ++frames;
        },
        1ms);
    std::vector<int> sequence;
    auto child = [&]() -> UiTask<int>
    {
        CHECK(std::this_thread::get_id() == thread);
        CHECK(&UiLoop::current() == &loop);
        sequence.push_back(1);
        co_await loop.nextAnimationTick();
        sequence.push_back(2);
        co_return 42;
    };
    auto flow = [&]() -> UiTask<void>
    {
        const int value = co_await child();
        sequence.push_back(3);
        co_await loop.delay(12ms);
        co_await loop.nextAnimationTick();
        CHECK(std::this_thread::get_id() == thread);
        CHECK(value == 42);
    };
    runUi(loop, flow());
    CHECK(sequence == std::vector<int>{ 1, 2, 3 });
    CHECK(frames > 0);
}

TEST_CASE("UI frame waits resume on distinct frames", "[ui][coroutine]")
{
    int frames{ };
    UiLoop loop([&]
        {
            ++frames;
        },
        1ms);
    auto flow = [&]() -> UiTask<void>
    {
        for (int i = 0; i < 5; ++i)
        {
            const int before = frames;
            co_await loop.nextAnimationTick();
            CHECK(frames > before);
        }
    };
    runUi(loop, flow());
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
    UiInput<bool> stop;
    UiLoop loop([&]
        {
            if (++frames == 2)
            {
                stop.offer(true);
            }
        },
        1ms);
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
                co_await loop.nextAnimationTick();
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
        co_await boost::cobalt::left_race(stop.wait(), child());
    };
    runUi(loop, flow());
    CHECK(destroyed);
    CHECK_FALSE(completed);
    bool reused{ };
    auto reuse = [&]() -> UiTask<void>
    {
        reused = true;
        co_return;
    };
    runUi(loop, reuse());
    CHECK(reused);
}

TEST_CASE("Display ticks do not accelerate coroutine animation frames", "[ui][coroutine]")
{
    int frames{ }, steps{ };
    UiInput<bool> stop;
    UiLoop loop([&]
        {
            ++frames;
        },
        1h);
    auto animation = [&]() -> UiTask<void>
    {
        for (;;)
        {
            co_await loop.nextAnimationTick();
            ++steps;
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        co_await boost::cobalt::left_race(stop.wait(), animation());
    };
    loop.start(application());
    for (int tick = 0; tick < 10; ++tick)
    {
        CHECK(loop.iterate());
    }
    CHECK(frames == 10);
    CHECK(steps == 1);
    stop.offer(true);
    loop.finish();
}

TEST_CASE("UI task exceptions propagate to the caller", "[ui][coroutine]")
{
    UiLoop loop([]
        {
        },
        1ms);
    auto immediate = []() -> UiTask<void>
    {
        co_return;
    };
    auto flow = [&]() -> UiTask<void>
    {
        co_await loop.nextAnimationTick();
        throw std::runtime_error("task failed");
    };
    CHECK_THROWS_WITH(runUi(loop, flow()), "task failed");
    runUi(loop, immediate());
}

TEST_CASE("Cobalt propagates frame failures and cancels the application", "[ui][coroutine]")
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
        co_await loop.nextAnimationTick();
    };
    CHECK_THROWS_WITH(runUi(loop, flow()), "frame failed");
    CHECK(destroyed);
}
