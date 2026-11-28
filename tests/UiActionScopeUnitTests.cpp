#include "UiRegion.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

TEST_CASE("Cancellation skips an accepted action factory before it starts", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "queued");
    UiInput<bool> stop;
    int invoked{ };
    memory.onInput = [&](Widget&)
    {
        CHECK(stop.offer(true));
        CHECK(screen.activate([&]
            {
                ++invoked;
            }));
    };
    auto finish = [&]() -> UiTask<void>
    {
        co_await stop.wait();
    };
    auto application = [&]() -> UiTask<void>
    {
        co_await boost::cobalt::left_race(finish(), ui.run(screen));
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(invoked == 0);
}

TEST_CASE("Action factories run after dispatch and close the gate immediately", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "bound");
    bool dispatching{ };
    int starts{ };
    const auto action = [&]() -> UiTask<void>
    {
        CHECK_FALSE(dispatching);
        ++starts;
        co_await ui.nextAnimationTick();
        co_await view.complete(9);
    };
    memory.onInput = [&](Widget&)
    {
        dispatching = true;
        CHECK(view.activate(action));
        CHECK_FALSE(view.activate(action));
        CHECK(starts == 0);
        dispatching = false;
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == 9);
        CHECK(starts == 1);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Synchronous actions run after dispatch and use the same busy gate", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "synchronous");
    bool dispatching{ };
    int invoked{ };
    auto change = [&]
    {
        CHECK_FALSE(dispatching);
        ++invoked;
    };
    UiAction action;
    SECTION("without a flow argument")
    {
        action = change;
    }
    SECTION("with a flow argument")
    {
        action = [&](UiFlow flow)
        {
            CHECK(flow.ownsInput(view));
            change();
        };
    }
    memory.onInput = [&](Widget&)
    {
        dispatching = true;
        if (!invoked)
        {
            CHECK(view.activate(action));
            CHECK_FALSE(view.activate(action));
            CHECK(invoked == 0);
        }
        else
        {
            CHECK(view.activate(view.resultAction(7)));
        }
        dispatching = false;
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == 7);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(invoked == 1);
}

TEST_CASE("Completed actions accept the next event without a frame or gesture cancellation", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    TestView view(memory, "actions");
    int pending{ }, completed{ }, firstFrame{ }, initialCancellations{ };
    memory.onPresent = [&]
    {
        if (memory.frames == 1)
        {
            pending = 2;
        }
    };
    auto driver = memory.driver();
    driver.inputPending = [&]
    {
        return pending != 0;
    };
    driver.dispatchInput = [&](UiSession&, Widget*, bool interactive, std::uint64_t)
    {
        if (!interactive || !pending)
        {
            return;
        }
        --pending;
        CHECK(view.activate([&](UiFlow) -> UiTask<void>
            {
                if (++completed == 1)
                {
                    firstFrame = memory.frames;
                    initialCancellations = view.pointerCancels;
                }
                else
                {
                    CHECK(memory.frames == firstFrame);
                    CHECK(view.pointerCancels == initialCancellations);
                    co_await view.complete(9);
                }
            }));
    };
    UiSession session(std::move(driver), 1ms);
    UiFlow ui(session);
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == 9);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(completed == 2);
}

TEST_CASE("A nested dialog accepts input while its parent action stays busy", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView parent(memory, "parent"), child(memory, "child");
    int parentInputs{ };
    bool afterDialog{ };
    memory.onInput = [&](Widget& view)
    {
        if (&view == &parent)
        {
            ++parentInputs;
            CHECK(parent.activate([&](UiFlow flow) -> UiTask<void>
                {
                    CHECK(co_await flow.run(child) == 3);
                    CHECK_FALSE(parent.activate([](UiFlow) -> UiTask<void>
                        {
                            co_return;
                        }));
                    co_await flow.nextAnimationTick();
                    afterDialog = true;
                    co_await parent.complete(7);
                }));
        }
        else
        {
            CHECK(&view == &child);
            CHECK_FALSE(parent.activate(
                [](UiFlow) -> UiTask<void>
                {
                    co_return;
                }));
            child.answer(3);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(parent) == 7);
        CHECK(afterDialog);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(parentInputs == 1);
}

TEST_CASE("Screen actions can destroy their originating control and then suspend", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "root");
    bool destroyed{ }, dispatching{ };

    struct Control : Widget
    {
        bool& destroyed;

        explicit Control(bool& value) : destroyed(value) { }

        ~Control() override
        {
            destroyed = true;
        }
    };

    auto* button = root.addChild<Control>(destroyed);
    button->setSize(50, 50);
    button->onClick([&, value = 11](UiFlow flow) -> UiTask<void>
        {
            CHECK_FALSE(dispatching);
            root.clearChilds();
            CHECK(destroyed);
            co_await flow.nextAnimationTick();
            co_await root.complete(value);
        });
    memory.onInput = [&](Widget&)
    {
        dispatching = true;
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.uiPosition = { 30, 30 };
        event.phase = PointerPhase::ButtonDown;
        root.dispatchPointerEvent(event);
        event.phase = PointerPhase::ButtonUp;
        root.dispatchPointerEvent(event);
        CHECK_FALSE(destroyed);
        dispatching = false;
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 11);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Action failure propagates after detaching the screen", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "failure");
    SECTION("coroutine failure")
    {
        view.onOpen([](UiFlow flow) -> UiTask<void>
            {
                co_await flow.nextAnimationTick();
                throw std::runtime_error("action failed");
            });
    }
    SECTION("synchronous failure")
    {
        view.onOpen([]
            {
                throw std::runtime_error("action failed");
            });
    }
    auto application = [&]() -> UiTask<void>
    {
        CHECK_THROWS_WITH(co_await ui.run(view), "action failed");
        CHECK_FALSE(ui.ownsInput(view));
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Shutdown unwinds an action before detaching its screen", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "cancel");
    bool started{ }, cleaned{ };
    view.onOpen(
        [&](UiFlow flow) -> UiTask<void>
        {
            started = true;
            UiScopeExit cleanup(
                [&]
                {
                    CHECK(ui.ownsInput(view));
                    cleaned = true;
                });
            for (;;)
            {
                co_await flow.nextAnimationTick();
            }
        });
    memory.onPresent = [&]
    {
        if (started)
        {
            session.requestShutdown();
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        try
        {
            co_await ui.run(view);
            FAIL("Shutdown should cancel run");
        } catch (const boost::system::system_error& error)
        {
            CHECK(error.code() == boost::asio::error::operation_aborted);
        }
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    runUi(session, application(), waitForShutdown(ui));
}
