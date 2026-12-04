#include "UiChoiceList.h"
#include "UiControls.h"
#include "UiTestSupport.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

TEST_CASE("Scrollable choices suppress activation after dragging and reset capture on cancellation",
    "[ui][interactions]")
{
    UiChoiceList list;
    list.layoutChoices({ 10, 20, 200, 100 }, 20, 25);
    PointerEvent event;
    event.source = PointerSource::Touch;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    event.uiPosition = { 30, 60 };
    CHECK(list.onPointerEvent(event) == Widget::PointerResult::Captured);
    event.phase = PointerPhase::Motion;
    event.uiPosition.y = 30;
    list.onPointerEvent(event);
    CHECK(list.offset().y > 0);
    event.phase = PointerPhase::ButtonUp;
    CHECK(list.onPointerEvent(event) == Widget::PointerResult::Handled);

    event.phase = PointerPhase::ButtonDown;
    list.onPointerEvent(event);
    event.phase = PointerPhase::Cancel;
    list.onPointerEvent(event);
    const auto offset = list.offset();
    event.phase = PointerPhase::Motion;
    event.uiPosition.y = -100;
    list.onPointerEvent(event);
    CHECK(list.offset().y == offset.y);

    event.uiPosition = { 30, 60 };
    const int tapped = list.indexAt(event.uiPosition);
    event.phase = PointerPhase::ButtonDown;
    list.onPointerEvent(event);
    event.phase = PointerPhase::ButtonUp;
    CHECK(list.onPointerEvent(event) == Widget::PointerResult::Clicked);
    CHECK(list.selected() == tapped);

    event.phase = PointerPhase::ButtonDown;
    list.onPointerEvent(event);
    list.scrollBy({ 0, 25 });
    event.phase = PointerPhase::ButtonUp;
    CHECK(list.onPointerEvent(event) == Widget::PointerResult::Handled);
    CHECK(list.selected() == tapped);

    EngineEvent key{ };
    key.type = EVENT_KEY_DOWN;
    key.key.key = SDLK_DOWN;
    list.dispatchInput(key);
    CHECK(list.selected() == tapped + 1);
    key.key.key = SDLK_END;
    list.dispatchInput(key);
    CHECK(list.offset().y == list.maximum().y);
}

TEST_CASE("Live scroll areas retain reading position and stop following on user input", "[ui][interactions]")
{
    UiScrollArea area;
    area.setFollowLatest(true);
    area.layout({ 10, 20, 200, 100 }, { 600, 1000 });
    CHECK(area.offset().y == 900);
    EngineEvent page{ };
    page.type = EVENT_KEY_DOWN;
    page.key.key = SDLK_PAGEUP;
    area.dispatchInput(page);
    CHECK_FALSE(area.followingLatest());
    const auto readingPosition = area.offset().y;
    area.layout({ 10, 20, 200, 100 }, { 600, 2000 });
    CHECK(area.offset().y == readingPosition);
    area.setFollowLatest(true);
    CHECK(area.offset().y == 1900);
}

TEST_CASE("Vertical scroll areas leave horizontal keys available to the parent", "[ui][focus]")
{
    UiScrollArea area(UiScrollArea::Keys::Vertical);
    area.layout({ 10, 20, 200, 100 }, { 200, 500 });

    CHECK_FALSE(area.scroll({ UiNavigation::Left }));
    CHECK_FALSE(area.scroll({ UiNavigation::Right }));
    CHECK(area.scroll({ UiNavigation::Down }));
    CHECK(area.offset().y == 30);
    CHECK(area.scroll({ UiNavigation::Last }));
    CHECK(area.offset().y == area.maximum().y);
}

TEST_CASE("Scroll areas keep child clicks separate from viewport dragging", "[ui][interactions]")
{
    Widget screen;
    auto* area = screen.addChild<UiScrollArea>(UiScrollArea::Keys::Pages);
    area->layout({ 10, 20, 200, 100 }, { 200, 500 });
    area->setFocusNavigation(UiFocusDirection::Vertical);
    auto* row = area->addChild<UiRegion>();
    row->setFrame({ 20, 30, 100, 30 });
    auto* hidden = area->addChild<UiRegion>();
    hidden->setVisible(false);

    PointerEvent event;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    event.uiPosition = { 30, 40 };
    screen.dispatchPointerEvent(event);
    CHECK(screen.focusedChild() == area);
    CHECK(area->focusedChild() == row);
    event.phase = PointerPhase::ButtonUp;
    screen.dispatchPointerEvent(event);
    event.phase = PointerPhase::Motion;
    event.uiPosition = { 150, 90 };
    screen.dispatchPointerEvent(event);
    CHECK(area->offset().y == 0);

    EngineEvent next{ };
    next.type = EVENT_KEY_DOWN;
    next.key.key = SDLK_TAB;
    area->focusChild(-1);
    screen.dispatchInput(next);
    CHECK(area->focusedChild() == row);
    event.phase = PointerPhase::Wheel;
    event.wheel.y = -1;
    event.uiPosition = { 30, 40 };
    screen.dispatchPointerEvent(event);
    CHECK(area->offset().y == 36);

    event.phase = PointerPhase::ButtonDown;
    event.uiPosition = { 150, 90 };
    screen.dispatchPointerEvent(event);
    event.phase = PointerPhase::Motion;
    event.uiPosition.y = 50;
    screen.dispatchPointerEvent(event);
    CHECK(area->offset().y == 76);
    event.phase = PointerPhase::ButtonUp;
    screen.dispatchPointerEvent(event);
}

TEST_CASE("Log scrollbars drag both axes and clamp at the ends", "[ui][scrollbar]")
{
    UiScrollState scroll;
    scroll.layout({ 10, 20, 200, 100 }, { 600, 1000 });
    const auto vertical = *scroll.scrollbar(UiScrollState::Axis::Vertical);
    CHECK(vertical.thumb.h == 32);
    CHECK(scroll.beginScrollbarDrag({ vertical.thumb.x + 8, vertical.thumb.y + 4 }));
    CHECK(scroll.drag({ vertical.thumb.x + 8, 1000 }));
    CHECK(scroll.offset().y == scroll.maximum().y);
    const float readingPosition = scroll.offset().y;
    scroll.layout({ 10, 20, 200, 100 }, { 600, 2000 });
    CHECK(scroll.drag({ vertical.thumb.x + 8, 1000 }));
    CHECK(scroll.offset().y == Catch::Approx(readingPosition));
    scroll.cancelDrag();
    const auto horizontal = *scroll.scrollbar(UiScrollState::Axis::Horizontal);
    CHECK(scroll.beginScrollbarDrag({ horizontal.thumb.x + 4, horizontal.thumb.y + 8 }));
    CHECK(scroll.drag({ 1000, horizontal.thumb.y + 8 }));
    CHECK(scroll.offset().x == scroll.maximum().x);
    scroll.cancelDrag();
    CHECK_FALSE(scroll.drag({ 0, 0 }));
    scroll.layout({ 10, 20, 200, 100 }, { 200, 100 });
    CHECK_FALSE(scroll.scrollbar(UiScrollState::Axis::Vertical));
    CHECK_FALSE(scroll.scrollbar(UiScrollState::Axis::Horizontal));
}

TEST_CASE("Popover children scroll and an outside click restores focus without activating the background",
    "[ui][coroutine][focus][pointer]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "popover");
    auto* controls = screen.addChild<UiFocusGroup>();
    auto* button = controls->addChild<UiRegion>();
    button->setFrame({ 20, 20, 60, 40 });
    button->focus();
    auto* shield = screen.addChild<UiRegion>();
    shield->setFrame({ 0, 0, 320, 260 });
    auto* popup = screen.addChild<UiFocusGroup>();
    auto* body = popup->addChild<UiScrollArea>();
    body->layout({ 110, 100, 130, 100 }, { 130, 1000 });
    int backgroundClicks{ };
    button->onClick([&](UiFlow) -> UiTask<void>
        {
            ++backgroundClicks;
            co_return;
        });
    shield->onClick([&](UiFlow) -> UiTask<void>
        {
            popup->setVisible(false);
            shield->setVisible(false);
            controls->focus();
            co_await screen.complete(9);
        });
    bool inspected{ };
    memory.onInput = [&](Widget& target)
    {
        if (inspected)
        {
            PointerEvent pointer;
            pointer.source = PointerSource::Mouse;
            pointer.button = SDL_BUTTON_LEFT;
            pointer.uiPosition = { 40, 40 };
            pointer.phase = PointerPhase::ButtonDown;
            target.dispatchPointerEvent(pointer);
            pointer.phase = PointerPhase::ButtonUp;
            target.dispatchPointerEvent(pointer);
            return;
        }
        inspected = true;
        body->focus();
        PointerEvent pointer;
        pointer.source = PointerSource::Mouse;
        pointer.button = SDL_BUTTON_LEFT;
        pointer.uiPosition = { 120, 150 };
        pointer.phase = PointerPhase::ButtonDown;
        target.dispatchPointerEvent(pointer);
        CHECK(screen.focusedChild() == popup);
        CHECK(popup->focusedChild() == body);
        pointer.uiPosition.y = 110;
        pointer.phase = PointerPhase::Motion;
        target.dispatchPointerEvent(pointer);
        pointer.phase = PointerPhase::ButtonUp;
        target.dispatchPointerEvent(pointer);
        CHECK(body->offset().y > 0);
        EngineEvent confirm{ };
        confirm.type = EVENT_KEY_UP;
        confirm.key.key = K_RETURN;
        target.dispatchInput(confirm);
        CHECK(screen.confirms == 0);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 9);
        CHECK(screen.focusedChild() == controls);
        CHECK(controls->focusedChild() == button);
        CHECK(backgroundClicks == 0);
    };
    runUi(session, application(), waitForShutdown(ui));
}
