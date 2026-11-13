#include "Button.h"
#include "Head.h"
#include "InputBox.h"
#include "Menu.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <concepts>

using namespace std::chrono_literals;
using namespace UiTests;

template <class View>
constexpr bool hasScreenResult = requires { typename View::Decision; };

static_assert(!hasScreenResult<TextBox> && !hasScreenResult<Button> && !hasScreenResult<Head>);
static_assert(!hasScreenResult<TextInput> && !hasScreenResult<MenuList>);
static_assert(hasScreenResult<DismissibleTextBox> && hasScreenResult<InputBox> && hasScreenResult<MenuText>);

static_assert(std::same_as<decltype(std::declval<Button&>()
                                   .setSize(120, 44)
                                   .setText("確認")
                                   .setFontSize(18)
                                   .setFlatStyle(120, 44)
                                   .setPosition(20, 20)
                                   .setFlatPrimary(true)),
    Button&>);
static_assert(std::same_as<decltype(std::declval<InputBox&>()
                                   .setPosition(20, 20)
                                   .setTitle("搜尋")
                                   .setText("內容")
                                   .setTextColor(Color{ 255, 255, 255, 255 })),
    InputBox&>);
static_assert(std::same_as<decltype(std::declval<UiCanvasRegion&>()
                                   .setFrame({ 0, 0, 100, 100 })
                                   .setVisible(true)
                                   .setEnabled(true)),
    UiCanvasRegion&>);

TEST_CASE("Typed output delivery is posted and busy presentations discard additional commands", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "view");
    int received{ }, published{ };
    CHECK(view.answer(99) == false);
    memory.onInput = [&](Widget&)
    {
        CHECK(view.answer(++published));
        CHECK(received == published - 1);
        CHECK(view.answer(99) == false);
    };
    auto flow = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == 1);
        ++received;
        for (int frame = 0; frame < 2; ++frame)
        {
            co_await ui.nextFrame();
        }
        CHECK(published == 1);
        CHECK(view.answer(99) == false);
        CHECK(co_await ui.run(view) == 2);
        ++received;
    };
    runUi(session, flow(), waitForShutdown(ui));
    CHECK(received == 2);
    CHECK(view.answer(99) == false);
}

TEST_CASE("Shutdown cancels queued screen completion before invocation", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "view");
    bool resumed{ };
    memory.onInput = [&](Widget&)
    {
        session.requestShutdown();
        view.answer(7);
    };
    auto flow = [&]() -> UiTask<void>
    {
        co_await ui.choose(view);
        resumed = true;
    };
    runUi(session, flow(), waitForShutdown(ui));
    CHECK_FALSE(resumed);
    CHECK(session.inputOwner() == nullptr);
    CHECK(view.answer(7) == false);
}

TEST_CASE("Screen lifetime work continues beneath a modal and waits for its dismissal", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView parent(memory, "parent"), log(memory, "log");
    bool paused{ }, finished{ }, dismissed{ };
    int steps{ }, pauses{ };
    auto playback = [&]() -> UiTask<void>
    {
        while (steps < 8)
        {
            co_await ui.nextFrame();
            if (!paused)
            {
                ++steps;
            }
        }
        finished = true;
        while (!ui.ownsInput(parent) || parent.actionRunning())
        {
            co_await ui.nextFrame();
        }
        CHECK(dismissed);
        co_await parent.complete(7);
    };
    parent.onClick(parent, ui::co_invoke([&](UiFlow flow) -> UiTask<void>
                               {
                                   CHECK(co_await flow.run(log) == 5);
                                   dismissed = true;
                               }));
    memory.onInput = [&](Widget& view)
    {
        if (&view == &parent)
        {
            EngineEvent event{ };
            event.type = EVENT_KEY_UP;
            event.key.key = K_RETURN;
            parent.dispatchInput(event);
        }
        else if (pauses == 0)
        {
            paused = true;
            ++pauses;
        }
        else if (paused)
        {
            paused = false;
            ++pauses;
        }
        else if (finished)
        {
            log.answer(5);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(parent, playback()) == 7);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(steps == 8);
    CHECK(pauses == 2);
}

TEST_CASE("Lifetime failures propagate and join action cleanup before detaching", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "failure");
    bool cleaned{ };
    screen.onOpen(ui::co_invoke([&](UiFlow flow) -> UiTask<void>
        {
            UiScopeExit cleanup([&]
                {
                    CHECK(ui.ownsInput(screen));
                    cleaned = true;
                });
            co_await flow.delay(1h);
        }));
    auto work = [&]() -> UiTask<void>
    {
        co_await ui.nextFrame();
        throw std::runtime_error("lifetime failed");
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK_THROWS_WITH(co_await ui.run(screen, work()), "lifetime failed");
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(screen));
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Closing joins screen work before detaching the view", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "work");
    bool started{ }, cleaned{ };
    auto work = [&](UiFlow flow) -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                CHECK(ui.ownsInput(view));
                cleaned = true;
            });
        started = true;
        for (;;)
        {
            co_await flow.nextFrame();
        }
    };
    memory.onInput = [&](Widget&)
    {
        if (started)
        {
            view.answer(1);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view, work(ui)) == 1);
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    runUi(session, application(), waitForShutdown(ui));
}
