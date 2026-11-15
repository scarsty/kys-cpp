#include "UiRegion.h"
#include "UiScrollArea.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

TEST_CASE("Focus survives child vector growth and sibling removal", "[ui][interactions][lifetime]")
{
    Widget group;

    auto* first = group.addChild<UiRegion>();
    auto* selected = group.addChild<UiRegion>();
    selected->focus();

    const auto capacity = group.getChilds().capacity();
    while (group.getChildCount() <= capacity)
    {
        group.addChild<UiRegion>();
    }
    CHECK(group.focusedChild() == selected);
    CHECK(selected->parent() == &group);
    group.removeChild(*first);
    CHECK(group.focusedChild() == selected);
    CHECK(group.focusedIndex() == 0);
    group.removeChild(*selected);
    CHECK(group.focusedChild() == nullptr);

    group.getChild(0)->focus();
    group.clearChilds();
    CHECK(group.focusedChild() == nullptr);
}

TEST_CASE("A child consuming input stops dispatch to its parent", "[ui][interactions]")
{
    struct Parent : Widget
    {
        int navigation{ };

        bool onNavigate(UiNavigation) override
        {
            ++navigation;
            return true;
        }
    } parent;

    auto area = parent.addChild<UiScrollArea>();
    area->layout({ 0, 0, 100, 100 }, { 100, 1000 });
    parent.focusChild(0);
    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = SDLK_PAGEDOWN;
    parent.dispatchInput(event);
    CHECK(area->offset().y > 0);
    CHECK(parent.navigation == 0);
}

TEST_CASE("Recreated menus restore nested focus and the input modality", "[ui][interactions][focus]")
{
    Widget original;
    original.addChild<UiRegion>();
    auto* originalGroup = original.addChild<UiRegion>();
    originalGroup->addChild<UiRegion>();
    originalGroup->addChild<UiRegion>()->focus();
    EngineEvent key{ };
    key.type = EVENT_KEY_DOWN;
    key.key.key = K_RIGHT;
    original.dispatchInput(key);
    bool keyboard = true;
    SECTION("keyboard") { }
    SECTION("pointer")
    {
        PointerEvent pointer;
        pointer.phase = PointerPhase::Motion;
        original.dispatchPointerEvent(pointer);
        keyboard = false;
    }
    const auto position = original.focusPosition();
    CHECK(position.children == std::vector<int>{ 1, 1 });
    CHECK(position.keyboard == keyboard);

    struct RestoredMenu : Widget
    {
        using Widget::hoverTarget;
    } recreated;
    recreated.addChild<UiRegion>();
    auto* group = recreated.addChild<UiRegion>();
    group->addChild<UiRegion>();
    auto* restored = group->addChild<UiRegion>();
    recreated.restoreFocusPosition(position);
    CHECK(recreated.focusedChild() == group);
    CHECK(group->focusedChild() == restored);
    Widget* expectedHover = keyboard ? restored : nullptr;
    CHECK(recreated.hoverTarget({ -1, -1 }) == expectedHover);

    group->removeChild(*restored);
    recreated.restoreFocusPosition(position);
    CHECK(recreated.focusedChild() == group);
    CHECK(group->focusedChild() == nullptr);
    group->addChild<UiRegion>()->setEnabled(false);
    recreated.restoreFocusPosition(position);
    CHECK(group->focusedChild() == nullptr);
}

TEST_CASE("Keyboard and gamepad shortcuts run on release without key collisions",
    "[ui][coroutine][interactions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "shortcuts");
    EngineEvent event{ };
    int expected{ };
    SECTION("keyboard")
    {
        event.type = EVENT_KEY_DOWN;
        event.key.key = K_TAB;
        expected = 1;
    }
    SECTION("gamepad")
    {
        event.type = EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.button = GAMEPAD_BUTTON_START;
        expected = 2;
    }
    screen.onShortcut(static_cast<BP_GameControllerButton>(K_TAB), screen.resultAction(99));
    screen.onShortcut(static_cast<KeyBoard>(GAMEPAD_BUTTON_START), screen.resultAction(99));
    screen.onShortcut(K_TAB, screen.resultAction(99));
    screen.onShortcut(K_TAB, screen.resultAction(1));
    screen.onShortcut(GAMEPAD_BUTTON_START, screen.resultAction(2));
    int inputs{ };
    memory.onInput = [&](Widget& target)
    {
        if (++inputs > 1)
        {
            event.type = expected == 1 ? EVENT_KEY_UP : EVENT_GAMEPAD_BUTTON_UP;
        }
        target.dispatchInput(event);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == expected);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(inputs == 2);
}

TEST_CASE("Pointer confirmation reaches the first bound ancestor once after dispatch",
    "[ui][coroutine][pointer][popup_text]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView popup(memory, "popup");
    popup.addChild<UiRegion>()->setFrame({ 0, 0, 1280, 720 });
    int childConfirms{ };
    int expected = 42;
    SECTION("background confirmation reaches the screen") { }
    SECTION("a bound child consumes confirmation")
    {
        expected = 9;
        auto* child = popup.addChild<UiRegion>();
        child->setFrame({ 10, 10, 100, 40 });
        popup.onClick(*child, [&](UiFlow)
            {
                ++childConfirms;
                return popup.complete(9);
            });
    }
    int inputPasses{ };
    memory.onInput = [&](Widget& target)
    {
        PointerEvent event;
        event.source = PointerSource::Touch;
        event.button = SDL_BUTTON_LEFT;
        event.uiPosition = { 30, 30 };
        if (++inputPasses == 1)
        {
            event.phase = PointerPhase::ButtonUp;
            target.dispatchPointerEvent(event);
            event.phase = PointerPhase::ButtonDown;
            target.dispatchPointerEvent(event);
            event.phase = PointerPhase::Cancel;
            target.dispatchPointerEvent(event);
            event.phase = PointerPhase::ButtonUp;
            target.dispatchPointerEvent(event);
            event.phase = PointerPhase::ButtonDown;
            target.dispatchPointerEvent(event);
            event.phase = PointerPhase::ButtonUp;
            event.uiPosition = { 1300, 600 };
            target.dispatchPointerEvent(event);
            return;
        }
        event.phase = PointerPhase::ButtonDown;
        event.uiPosition = { 30, 30 };
        target.dispatchPointerEvent(event);
        event.phase = PointerPhase::ButtonUp;
        target.dispatchPointerEvent(event);
        target.dispatchPointerEvent(event);
        CHECK(popup.confirms == 0);
        CHECK(childConfirms == 0);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(popup) == expected);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(inputPasses == 2);
    CHECK(popup.confirms == (expected == 42 ? 1 : 0));
    CHECK(childConfirms == (expected == 9 ? 1 : 0));
}

TEST_CASE("Keyboard activation and text entry follow the focused child",
    "[ui][coroutine][session][input]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);

    struct InputControl : Widget
    {
        int keys{ };
        int confirms{ };

        InputControl()
        {
            onClick(*this, [this](UiFlow) -> UiTask<void>
                {
                    ++confirms;
                    return boost::cobalt::noop{ };
                });
        }

        bool onTextInputEvent(EngineEvent&) override
        {
            ++keys;
            return false;
        }

        std::optional<UiRect> textInputArea() const override
        {
            return UiRect{ 0, 0, 100, 20 };
        }
    };

    TestView root(memory, "text-focus");

    auto* selected = root.addChild<InputControl>();
    auto* editing = root.addChild<InputControl>();
    editing->focus();

    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = K_RIGHT;
    root.dispatchInput(event);
    CHECK(editing->keys == 1);
    CHECK(selected->keys == 0);
    CHECK(root.textInputTarget() == editing);
    CHECK(root.focusedIndex() == 1);

    event.type = EVENT_KEY_UP;
    event.key.key = K_RETURN;
    memory.onInput = [&](Widget& target)
    {
        if (!editing->confirms)
        {
            target.dispatchInput(event);
            CHECK(editing->confirms == 0);
        }
        else if (!selected->confirms)
        {
            selected->focus();
            target.dispatchInput(event);
            CHECK(selected->confirms == 0);
        }
        else
        {
            CHECK(root.activate([&](UiFlow)
                {
                    return root.complete(0);
                }));
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 0);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(selected->confirms == 1);
    CHECK(editing->confirms == 1);
    CHECK(root.confirms == 0);
    CHECK(root.textInputTarget() == selected);
}

TEST_CASE("Invalidating pointer ownership cancels the screen once with or without capture", "[ui][pointer]")
{
    struct Screen : TestView
    {
        using TestView::TestView;
        using Widget::invalidatePointerOwnership;
    };

    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    Screen screen(memory, "pointer-reset");
    screen.setSize(200, 100);
    auto* child = screen.addChild<UiRegion>();
    child->setFrame({ 0, 0, 100, 100 });
    auto presentation = ui.open(screen);

    PointerEvent event;
    event.phase = PointerPhase::ButtonDown;
    event.button = SDL_BUTTON_LEFT;
    event.uiPosition = { 30, 30 };
    SECTION("a child owns capture") { }
    SECTION("the screen owns capture") { event.uiPosition.x = 150; }
    screen.dispatchPointerEvent(event);
    const int before = screen.pointerCancels;
    screen.invalidatePointerOwnership();
    CHECK(screen.pointerCancels == before + 1);
    CHECK(child->getState() == Widget::NodeNormal);
    CHECK(screen.getState() == Widget::NodeNormal);
    screen.invalidatePointerOwnership();
    CHECK(screen.pointerCancels == before + 2);
}

TEST_CASE("Context actions require an explicit binding independently of dismissal", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "context");
    int expected = 1;
    view.onDismiss([&](UiFlow)
        {
            return view.complete(1);
        });
    SECTION("right click without a binding is ignored") { }
    SECTION("right click uses an explicit context action")
    {
        expected = 2;
        view.onContextMenu([&](UiFlow)
            {
                return view.complete(2);
            });
    }
    SECTION("an explicit back binding handles right click")
    {
        expected = 3;
        view.onBack(view.resultAction(3));
    }
    int inputs{ };
    memory.onInput = [&](Widget& target)
    {
        if (++inputs > 1)
        {
            EngineEvent escape{ };
            escape.type = EVENT_KEY_UP;
            escape.key.key = K_ESCAPE;
            target.dispatchInput(escape);
            return;
        }
        PointerEvent event;
        event.source = PointerSource::Mouse;
        event.button = SDL_BUTTON_RIGHT;
        event.phase = PointerPhase::ButtonUp;
        target.dispatchPointerEvent(event);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == expected);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(inputs == (expected == 1 ? 2 : 1));
}
