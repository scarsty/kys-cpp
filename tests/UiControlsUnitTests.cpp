#include "UiControls.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

TEST_CASE("Value controls use deferred actions and consume activation while busy",
    "[ui][coroutine][actions][interactions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);

    struct Screen : TestView
    {
        using TestView::TestView;
        bool dispatching{ };
        int changes{ };
        int parentConfirms{ };

        bool onEvent(EngineEvent& event) override
        {
            if (isPressOK(event))
            {
                ++parentConfirms;
            }
            return false;
        }
    } screen(memory, "values");

    auto* toggle = screen.addChild<UiToggle>(true);
    auto* choice = screen.addChild<UiChoice>(3, 2);
    const auto changed = [&](auto)
    {
        CHECK_FALSE(screen.dispatching);
        ++screen.changes;
    };
    toggle->onChange(changed);
    choice->onChange(changed);
    memory.onInput = [&](Widget& target)
    {
        if (screen.changes == 2)
        {
            CHECK(screen.activate([&](UiFlow)
                {
                    return screen.complete(9);
                }));
            return;
        }
        (screen.changes ? static_cast<Widget*>(choice) : toggle)->focus();
        const int before = screen.changes;
        screen.dispatching = true;
        EngineEvent event{ };
        event.type = EVENT_KEY_UP;
        event.key.key = K_RETURN;
        target.dispatchInput(event);
        target.dispatchInput(event);
        CHECK(screen.changes == before);
        screen.dispatching = false;
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 9);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK_FALSE(toggle->value());
    CHECK(choice->value() == 0);
    CHECK(screen.parentConfirms == 0);
    CHECK(screen.confirms == 0);
}

TEST_CASE("Value controls clamp sliders and wrap choices", "[ui][interactions]")
{
    UiSlider high(98), low(2);
    CHECK(high.onNavigate({ UiNavigation::Right }));
    CHECK(high.value() == 100);
    low.onNavigate({ UiNavigation::Left });
    CHECK(low.value() == 0);
    UiChoice choice(3);
    choice.onNavigate({ UiNavigation::Right });
    CHECK(choice.value() == 1);
    choice.onNavigate({ UiNavigation::Left });
    CHECK(choice.value() == 0);
    choice.onNavigate({ UiNavigation::Left });
    CHECK(choice.value() == 2);
}

TEST_CASE("Value controls notify their explicit listener only when the value changes", "[ui][interactions]")
{
    Widget screen;
    auto* group = screen.addChild<Widget>();
    auto* slider = group->addChild<UiSlider>(95);
    int changes{ };
    slider->onChange([&](int value)
        {
            CHECK(value == slider->value());
            ++changes;
        });
    slider->focus();
    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = SDLK_RIGHT;
    screen.dispatchInput(event);
    CHECK(slider->value() == 100);
    CHECK(changes == 1);
    screen.dispatchInput(event);
    CHECK(changes == 1);
}

TEST_CASE("Finite lifetime work leaves the screen open and preserves slider capture", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "slider");
    auto* slider = screen.addChild<UiSlider>();
    slider->layoutTrack({ 0, 0, 100, 30 }, 0, 100);
    int changes{ };
    slider->onChange([&](int)
        {
            CHECK_FALSE(screen.actionRunning());
            ++changes;
        });
    bool workFinished{ };
    int stage{ }, previousFrame{ };
    auto work = [&]() -> UiTask<void>
    {
        co_await ui.nextFrame();
        workFinished = true;
    };
    memory.onInput = [&](Widget& view)
    {
        if (memory.frames == previousFrame)
        {
            return;
        }
        previousFrame = memory.frames;
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.insidePresent = true;
        event.uiPosition = { float(stage == 0 ? 25 : 90), 15 };
        event.phase = stage == 0 ? PointerPhase::ButtonDown : stage == 3 ? PointerPhase::ButtonUp :
                                                                           PointerPhase::Motion;
        view.dispatchPointerEvent(event);
        if (++stage == 4)
        {
            CHECK(workFinished);
            screen.answer(slider->value());
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen, work()) == 90);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(stage == 4);
    CHECK(changes == 2);
}
