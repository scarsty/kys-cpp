#include "Button.h"
#include "Head.h"
#include "InputBox.h"
#include "Menu.h"
#include "UiChoiceList.h"
#include "UiControls.h"
#include "UiFlow.h"
#include "UiGestures.h"
#include "UiScreen.h"
#include "UiScrollState.h"
#include "UiTestDriver.h"
#include "Widget.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <chrono>
#include <string>

using namespace std::chrono_literals;

template <class View>
constexpr bool hasScreenResult = requires { typename View::Decision; };

static_assert(!hasScreenResult<TextBox> && !hasScreenResult<Button> && !hasScreenResult<Head>);
static_assert(!hasScreenResult<TextInput> && !hasScreenResult<MenuList>);
static_assert(hasScreenResult<DismissibleTextBox> && hasScreenResult<InputBox> && hasScreenResult<MenuText>);

TEST_CASE("Focus survives child vector growth and sibling removal", "[ui][interactions][lifetime]")
{
    Widget group;

    auto* first = group.addChild<UiRegion>();
    auto* selected = group.addChild<UiRegion>();
    first->setState(Widget::NodePress);
    selected->focus();
    CHECK(first->getState() == Widget::NodePress);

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

TEST_CASE("Navigation uses the same intent for keyboard and controller and skips disabled targets",
          "[ui][interactions]")
{
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = SDLK_LEFT;
    SDL_Event pad{};
    pad.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    pad.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    CHECK(uiNavigation(key)->action == uiNavigation(pad)->action);
    key.key.key = SDLK_TAB;
    key.key.mod = SDL_KMOD_SHIFT;
    CHECK(uiNavigation(key)->action == UiNavigation::Previous);
    CHECK(nextUiFocus(0, 4, 1, [](int i) { return i == 0 || i == 3; }) == 3);
    CHECK(nextUiFocus(0, 4, -1, [](int i) { return i == 0 || i == 3; }) == 3);
    CHECK(nextUiFocus(-1, 0) == -1);
}

TEST_CASE("Scrollable choices suppress activation after dragging and reset capture on cancellation",
          "[ui][interactions]")
{
    UiChoiceList list;
    list.layoutChoices({10, 20, 200, 100}, 20, 25);
    PointerEvent event;
    event.source = PointerSource::Touch;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    event.uiPosition = {30, 60};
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
}

TEST_CASE("Live scroll areas retain reading position and stop following on user input", "[ui][interactions]")
{
    UiScrollArea area;
    area.setFollowLatest(true);
    area.layout({10, 20, 200, 100}, {600, 1000});
    CHECK(area.offset().y == 900);
    area.onNavigate({UiNavigation::PageUp});
    CHECK_FALSE(area.followingLatest());
    const auto readingPosition = area.offset().y;
    area.layout({10, 20, 200, 100}, {600, 2000});
    CHECK(area.offset().y == readingPosition);
    area.setFollowLatest(true);
    CHECK(area.offset().y == 1900);
}

TEST_CASE("A child consuming input stops dispatch to its parent", "[ui][interactions]")
{
    struct Parent : Widget
    {
        int navigation{};
        int raw{};
        bool onNavigate(UiNavigation) override
        {
            ++navigation;
            return true;
        }

        bool onEvent(EngineEvent&) override
        {
            ++raw;
            return false;
        }
    } parent;
    auto area = parent.addChild<UiScrollArea>();
    area->layout({0, 0, 100, 100}, {100, 1000});
    parent.focusChild(0);
    EngineEvent event{};
    event.type = EVENT_KEY_DOWN;
    event.key.key = SDLK_PAGEDOWN;
    parent.dispatchInput(event);
    CHECK(area->offset().y > 0);
    CHECK(parent.navigation == 0);
    CHECK(parent.raw == 0);
    event.type = EVENT_KEY_UP;
    event.key.key = SDLK_RETURN;
    parent.dispatchInput(event);
    CHECK(parent.raw == 0);
    event.key.key = SDLK_X;
    parent.dispatchInput(event);
    CHECK(parent.raw == 1);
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

    CHECK(area->onNavigate({ UiNavigation::Next }));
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

TEST_CASE("Portrait gestures preserve target identity and consume long press releases", "[ui][interactions]")
{
    UiPressGesture gesture;
    PointerEvent event;
    event.source = PointerSource::Touch;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    const UiPressTarget first{"piece:1", "piece:1", false, true};
    const UiPressTarget replacement{"piece:2", "piece:2", false, true};
    gesture.process(event, first, 0);
    event.phase = PointerPhase::ButtonUp;
    CHECK(gesture.process(event, replacement, 10).action == UiPressResult::None);
    event.phase = PointerPhase::ButtonDown;
    gesture.process(event, first, 100);
    CHECK(gesture.canPreview());
    CHECK(gesture.previewVisible(451));
    event.phase = PointerPhase::ButtonUp;
    CHECK(gesture.process(event, first, 451).action == UiPressResult::PreviewReleased);
    CHECK(gesture.pressed().empty());
    CHECK_FALSE(gesture.canPreview());
    event.phase = PointerPhase::ButtonDown;
    gesture.process(event, first, 500);
    event.phase = PointerPhase::Motion;
    gesture.process(event, replacement, 510);
    gesture.process(event, first, 520);
    CHECK_FALSE(gesture.canPreview());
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

namespace
{
UiTask<void> waitForShutdown(UiFlow& ui)
{
    for (;;)
    {
        co_await ui.nextFrame();
    }
}

struct MemoryUi
{
    int frames{ };
    int dismissals{ };
    std::vector<std::string> drawn;
    std::function<void()> onPresent = []
    {
    };
    std::function<void(Widget&)> onInput = [](Widget&)
    {
    };
    UiSession::Driver driver()
    {
        return {
            .present =
                [this]
            {
                if (++frames > 100)
                {
                    throw std::runtime_error("UI did not finish");
                }
                onPresent();
            },
            .toggleFullscreen = []
            {
            },
            .drawScrim = []
            {
            },
            .modalDismissed = [this]
            {
                ++dismissals;
            },
            .dispatchInput = [this](Widget* view, bool interactive, std::uint64_t)
            {
                if (interactive)
                {
                    onInput(*view);
                }
            },
            .inputPending = []
            {
                return false;
            },
            .inputTime = []
            {
                return std::uint64_t{ };
            },
        };
    }
};

class TestPointer
{
public:
    TestPointer() : geometry_(pointer_.presentGeometry()), previous_(pointer_.logicalPointerUiPosition())
    {
        pointer_.commitPresentGeometry({ .windowWidth = 1280,
                                         .windowHeight = 720,
                                         .presentRect = { 0, 0, 1280, 720 },
                                         .uiWidth = 1280,
                                         .uiHeight = 720 });
    }

    ~TestPointer()
    {
        move(previous_.x, previous_.y);
        pointer_.commitPresentGeometry(geometry_);
    }

    void move(float x, float y)
    {
        SDL_Event event{ };
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.x = x;
        event.motion.y = y;
        pointer_.makeMousePointerEvent(event);
    }

private:
    PointerInput& pointer_ = PointerInput::instance();
    PresentGeometrySnapshot geometry_;
    SDL_FPoint previous_;
};

class TestView : public UiScreen<int>
{
public:
    using Decision = int;
    TestView(MemoryUi& memory, std::string name) : memory_(memory), name_(std::move(name))
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        onClick(*this, [this](UiFlow)
            {
                ++confirms;
                return complete(42);
            });
    }

    bool answer(int value) { return completeFromInput(value); }
    void draw() override
    {
        memory_.drawn.push_back(name_);
    }
    void onPointerInputReset() override
    {
        ++resets;
    }
    int resets{ };
    int confirms{ };

private:
    MemoryUi& memory_;
    std::string name_;
};
}    //namespace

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

        void onValueChanged() override
        {
            CHECK_FALSE(dispatching);
            ++changes;
        }

        bool onEvent(EngineEvent& event) override
        {
            if (isPressOK(event))
            {
                ++parentConfirms;
            }
            return false;
        }
    } screen(memory, "values");

    auto* toggle = screen.addChild<UiToggle>();
    auto* choice = screen.addChild<UiChoice>(3);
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
    CHECK(toggle->value());
    CHECK(choice->value() == 1);
    CHECK(screen.parentConfirms == 0);
    CHECK(screen.confirms == 0);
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
    screen.onClick(*button, ui::co_invoke([&](UiFlow) -> UiTask<void>
                                {
                                    ++backgroundClicks;
                                    co_return;
                                }));
    screen.onClick(*shield, ui::co_invoke([&](UiFlow) -> UiTask<void>
                                {
                                    popup->setVisible(false);
                                    shield->setVisible(false);
                                    controls->focus();
                                    co_await screen.complete(9);
                                }));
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

TEST_CASE("Screen composition replaces the background and dims once at the root", "[ui][coroutine][presentation]")
{
    MemoryUi memory;
    auto driver = memory.driver();
    driver.drawScrim = [&]
    {
        memory.drawn.push_back("dim");
    };
    UiSession session(std::move(driver), 1ms);
    UiFlow ui(session);
    TestView previous(memory, "previous");

    struct Content : UiFocusGroup
    {
        explicit Content(MemoryUi& memory) : memory(memory) { }

        void drawBackground() override { memory.drawn.push_back("background"); }

        void draw() override { memory.drawn.push_back("content"); }

        MemoryUi& memory;
    };

    struct Screen : UiScreen<int, Content>
    {
        explicit Screen(MemoryUi& memory) : UiScreen(memory) { setBackgroundPolicy(UiBackground::None); }

        bool answer() { return completeFromInput(7); }
    } screen(memory);

    struct Child : Widget
    {
        explicit Child(MemoryUi& memory) : memory(memory) { }

        void draw() override { memory.drawn.push_back("child"); }

        MemoryUi& memory;
    };

    screen.setDimBackground(true);
    screen.addChild<Child>(memory)->setDimBackground(true);
    memory.onPresent = [&]
    {
        CHECK((memory.drawn == std::vector<std::string>{ "background", "dim", "content", "child" }));
        memory.drawn.clear();
    };
    memory.onInput = [&](Widget& view)
    {
        CHECK(&view == &screen);
        screen.answer();
    };
    auto flow = [&]() -> UiTask<void>
    {
        auto backdrop = ui.openWithoutInput(previous);
        CHECK(co_await ui.run(screen) == 7);
    };
    runUi(session, flow(), waitForShutdown(ui));
}

TEST_CASE("Shared focus skips disabled controls and slider navigation clamps its value", "[ui][interactions]")
{
    UiFocusGroup group;
    auto first = group.addChild<UiRegion>();
    auto disabled = group.addChild<UiRegion>();
    auto last = group.addChild<UiSlider>();
    disabled->setEnabled(false);
    group.focusChild(0);
    CHECK(group.onNavigate({UiNavigation::Next}));
    CHECK(group.focusedIndex() == 2);
    last->setValue(98);
    CHECK(last->onNavigate({UiNavigation::Right}));
    CHECK(last->value() == 100);
    last->setValue(2);
    last->onNavigate({UiNavigation::Left});
    CHECK(last->value() == 0);
    CHECK(group.onNavigate({UiNavigation::Next}));
    CHECK(group.focusedIndex() == 0);
    UiChoice choice(3);
    choice.onNavigate({ UiNavigation::Right });
    CHECK(choice.value() == 1);
    choice.onNavigate({UiNavigation::Left});
    CHECK(choice.value() == 0);
    choice.onNavigate({UiNavigation::Left});
    CHECK(choice.value() == 2);
}

TEST_CASE("Controller navigation repeats and releases through the common input boundary", "[ui][interactions]")
{
    UiNavigationRepeat repeat;
    SDL_Event event{};
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    repeat.observe(event, 100);
    CHECK_FALSE(repeat.poll(349));
    CHECK(repeat.poll(350)->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    CHECK_FALSE(repeat.poll(449));
    CHECK(repeat.poll(450));
    event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    repeat.observe(event, 451);
    CHECK_FALSE(repeat.poll(900));
}

TEST_CASE("Screen presentation hides covered controls but keeps their scene backgrounds",
          "[ui][coroutine][presentation]")
{
    struct Scene : Widget
    {
        int backgrounds{}, foregrounds{};
        void drawBackground() override
        {
            ++backgrounds;
        }
        void draw() override
        {
            ++foregrounds;
        }
    } scene;
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiScreen<int> dialog;
    memory.onInput = [&](Widget&)
    {
        dialog.activate([&](UiFlow)
            {
                return dialog.complete(7);
            });
    };
    auto flow = [&]() -> UiTask<void> {
        auto world = ui.open(scene);
        CHECK(co_await ui.run(dialog) == 7);
    };
    runUi(session, flow(), waitForShutdown(ui));
    CHECK(scene.backgrounds == memory.frames);
    CHECK(scene.foregrounds == 0);
}

TEST_CASE("Scoped presentations restore focus while visuals without input stay visible", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView parent(memory, "parent"), decoration(memory, "decoration"), child(memory, "child");
    memory.onInput = [&](Widget& view)
    {
        CHECK(&view == &child);
        child.answer(7);
    };
    auto flow = [&]() -> UiTask<void> {
        auto main = ui.open(parent);
        {
            auto visible = ui.openWithoutInput(decoration);
            CHECK(ui.ownsInput(parent));
            CHECK(co_await ui.choose(child) == 7);
            CHECK(ui.ownsInput(parent));
        }
        CHECK(session.ownsInput(parent));
        CHECK(parent.resets >= 2);
    };
    runUi(session, flow(), waitForShutdown(ui));
    CHECK(session.inputOwner() == nullptr);
    CHECK(memory.dismissals == 2);
    CHECK(std::ranges::count(memory.drawn, "parent") == memory.frames);
    CHECK(std::ranges::count(memory.drawn, "decoration") == memory.frames);
    CHECK(std::ranges::count(memory.drawn, "child") == memory.frames);
}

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

TEST_CASE("System dialogs and decorations retain priority over later content", "[ui][coroutine][session]")
{
    MemoryUi memory;
    TestView parent(memory, "parent"), late(memory, "late"), prompt(memory, "system");
    TestView systemDecoration(memory, "system decoration"), systemChild(memory, "system child");
    bool childCoveredLate{ };
    bool promptCoveredLate{ };
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiFlow systemUi(session, UiPriority::System);
    auto system = [&]() -> UiTask<void>
    {
        co_await systemUi.nextFrame();
        {
            auto decoration = systemUi.openWithoutInput(systemDecoration);
            prompt.onOpen(ui::co_invoke(
                [&](UiFlow flow) -> UiTask<void>
                {
                    CHECK(co_await flow.run(systemChild) == 9);
                }));
            CHECK(co_await systemUi.run(prompt) == 0);
        }
        co_await waitForShutdown(systemUi);
    };
    memory.onPresent = [&]
    {
        if (std::ranges::find(memory.drawn, "late") != memory.drawn.end())
        {
            if (session.inputOwner() == &systemChild)
            {
                childCoveredLate = true;
                CHECK((memory.drawn == std::vector<std::string>{"parent", "late", "system decoration",
                                                                "system", "system child"}));
            }
            else if (session.inputOwner() == &prompt)
            {
                promptCoveredLate = true;
                CHECK((memory.drawn ==
                       std::vector<std::string>{"parent", "late", "system decoration", "system"}));
            }
        }
        memory.drawn.clear();
    };
    memory.onInput = [&](Widget& view)
    {
        if (&view == &systemChild)
        {
            if (memory.frames >= 3)
            {
                systemChild.answer(9);
            }
        }
        else if (&view == &prompt)
        {
            prompt.answer(0);
        }
        else
        {
            CHECK(&view == &late);
            late.answer(8);
        }
    };
    auto flow = [&]() -> UiTask<void> {
        auto content = ui.open(parent);
        for (int frame = 0; frame < 2; ++frame)
        {
            co_await ui.nextFrame();
        }
        CHECK(co_await ui.choose(late) == 8);
    };
    runUi(session, flow(), system());
    CHECK(childCoveredLate);
    CHECK(promptCoveredLate);
    CHECK(memory.dismissals == 4);
}

TEST_CASE("Session joins both workflows before returning or propagating failure", "[ui][coroutine][session]")
{
    enum class Finish
    {
        Application,
        ApplicationFailure,
        SystemFailure,
        SystemReturn,
        FrameFailure
    };
    Finish finish{ };
    std::string expectedError;
    SECTION("Application completes")
    {
        finish = Finish::Application;
    }
    SECTION("Application fails")
    {
        finish = Finish::ApplicationFailure;
        expectedError = "application failed";
    }
    SECTION("System workflow fails")
    {
        finish = Finish::SystemFailure;
        expectedError = "system failed";
    }
    SECTION("System workflow completes")
    {
        finish = Finish::SystemReturn;
    }
    SECTION("Platform frame fails")
    {
        finish = Finish::FrameFailure;
        expectedError = "frame failed";
    }

    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "application");
    bool applicationDestroyed{ };
    bool systemDestroyed{ };
    memory.onPresent = [&]
    {
        if (finish == Finish::FrameFailure)
        {
            throw std::runtime_error("frame failed");
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                applicationDestroyed = true;
            });
        auto screen = ui.open(view);
        if (finish == Finish::Application || finish == Finish::ApplicationFailure)
        {
            co_await ui.nextFrame();
            if (finish == Finish::ApplicationFailure)
            {
                throw std::runtime_error("application failed");
            }
        }
        else
        {
            co_await ui.delay(1h);
        }
    };
    auto system = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                systemDestroyed = true;
            });
        if (finish == Finish::SystemFailure || finish == Finish::SystemReturn)
        {
            co_await ui.nextFrame();
            if (finish == Finish::SystemFailure)
            {
                throw std::runtime_error("system failed");
            }
        }
        else
        {
            co_await waitForShutdown(ui);
        }
    };
    if (expectedError.empty())
    {
        runUi(session, application(), system());
    }
    else
    {
        CHECK_THROWS_WITH(runUi(session, application(), system()), expectedError);
    }
    CHECK(applicationDestroyed);
    CHECK(systemDestroyed);
    CHECK(session.inputOwner() == nullptr);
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
            EngineEvent event{};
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

TEST_CASE("Finite lifetime work leaves the screen open and preserves slider capture", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "slider");
    auto* slider = screen.addChild<UiSlider>();
    slider->layoutTrack({0, 0, 100, 30}, 0, 100);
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
            return;
        previousFrame = memory.frames;
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.insidePresent = true;
        event.uiPosition = {float(stage == 0 ? 25 : 90), 15};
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
        CHECK(screen.activate([&](UiFlow)
            {
                ++invoked;
                return screen.complete(1);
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

TEST_CASE("Keyboard activation and text entry follow focus independently of visual selection",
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

        bool onEvent(EngineEvent&) override
        {
            ++keys;
            return false;
        }

        std::optional<SDL_Rect> textInputArea() const override
        {
            return SDL_Rect{ 0, 0, 100, 20 };
        }
    };

    TestView root(memory, "text-focus");

    auto* selected = root.addChild<InputControl>();
    auto* editing = root.addChild<InputControl>();
    selected->setState(Widget::NodePress);
    editing->focus();

    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = K_RIGHT;
    root.dispatchInput(event);
    CHECK(editing->keys == 1);
    CHECK(selected->keys == 0);
    CHECK(root.textInputTarget() == editing);
    CHECK(root.focusedIndex() == 1);
    CHECK(selected->getState() == Widget::NodePress);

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

TEST_CASE("Activation rejects old holds independently and clears disconnected gamepads",
    "[ui][coroutine][session][input]")
{
    UiActivationGate gate;
    SDL_Event event{ };
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_RETURN;
    CHECK(gate.observe(event, true));
    gate.rejectHeld();
    event.key.key = SDLK_SPACE;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_KEY_UP;
    CHECK(gate.observe(event, true));
    event.key.key = SDLK_RETURN;
    event.type = SDL_EVENT_KEY_UP;
    CHECK_FALSE(gate.observe(event, true));
    event.type = SDL_EVENT_KEY_DOWN;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_KEY_UP;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.which = 5;
    event.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
    CHECK(gate.observe(event, true));
    gate.rejectHeld();
    gate.removeGamepad(5);
    event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    CHECK_FALSE(gate.observe(event, true));
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    CHECK(gate.observe(event, true));
}

TEST_CASE("Action factories run after dispatch and close the gate immediately", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "bound");
    bool dispatching{};
    int starts{};
    const auto action = ui::co_invoke([&](UiFlow flow) -> UiTask<void> {
        CHECK_FALSE(dispatching);
        ++starts;
        co_await flow.nextFrame();
        co_await view.complete(9);
    });
    memory.onInput = [&](Widget &) {
        dispatching = true;
        CHECK(view.activate(action));
        CHECK_FALSE(view.activate(action));
        CHECK(starts == 0);
        dispatching = false;
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(view) == 9);
        CHECK(starts == 1);
    };
    runUi(session, application(), waitForShutdown(ui));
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

TEST_CASE("Enter activates the focused action before a separate Continue control", "[ui][coroutine][focus]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "overview");
    auto* unit = view.addChild<UiRegion>();
    auto* proceed = view.addChild<UiRegion>();
    int inspections{ };
    view.onClick(*unit, ui::co_invoke([&](UiFlow) -> UiTask<void>
                            {
                                ++inspections;
                                co_return;
                            }));
    view.onClick(*proceed, [&](UiFlow)
        {
            return view.complete(9);
        });
    memory.onInput = [&](Widget& target)
    {
        (inspections < 2 ? unit : proceed)->focus();
        EngineEvent event{ };
        event.type = EVENT_KEY_UP;
        event.key.key = K_RETURN;
        target.dispatchInput(event);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view) == 9);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(inspections == 2);
    CHECK(view.confirms == 0);
}

TEST_CASE("Completed actions accept the next event without a frame or screen reset", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    TestView view(memory, "actions");
    int pending{ }, completed{ }, firstFrame{ }, initialResets{ };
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
    driver.dispatchInput = [&](Widget*, bool interactive, std::uint64_t)
    {
        if (!interactive || !pending)
        {
            return;
        }
        --pending;
        CHECK(view.activate(ui::co_invoke([&](UiFlow) -> UiTask<void>
            {
                if (++completed == 1)
                {
                    firstFrame = memory.frames;
                    initialResets = view.resets;
                }
                else
                {
                    CHECK(memory.frames == firstFrame);
                    CHECK(view.resets == initialResets);
                    co_await view.complete(9);
                }
            })));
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
    int parentInputs{};
    bool afterDialog{};
    memory.onInput = [&](Widget &view) {
        if (&view == &parent)
        {
            ++parentInputs;
            CHECK(parent.activate(ui::co_invoke([&](UiFlow flow) -> UiTask<void> {
                CHECK(co_await flow.run(child) == 3);
                CHECK_FALSE(parent.activate(ui::co_invoke([](UiFlow) -> UiTask<void> { co_return; })));
                co_await flow.nextFrame();
                afterDialog = true;
                co_await parent.complete(7);
            })));
        }
        else
        {
            CHECK(&view == &child);
            CHECK_FALSE(parent.activate(ui::co_invoke(
                [](UiFlow) -> UiTask<void>
                {
                    co_return;
                })));
            child.answer(3);
        }
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(parent) == 7);
        CHECK(afterDialog);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(parentInputs == 1);
}

TEST_CASE("Closing joins screen work before detaching the view", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "work");
    bool started{}, cleaned{};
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
            view.answer(1);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(view, work(ui)) == 1);
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Screen actions can destroy their originating control and then suspend", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "root");
    bool destroyed{}, dispatching{};
    struct Control : Widget
    {
        bool& destroyed;
        explicit Control(bool& value) : destroyed(value) {}
        ~Control() override
        {
            destroyed = true;
        }
    };
    auto* button = root.addChild<Control>(destroyed);
    button->setSize(50, 50);
    root.onClick(*button, ui::co_invoke(
                              [&, value = 11](UiFlow flow) -> UiTask<void>
                              {
                                  CHECK_FALSE(dispatching);
                                  root.clearChilds();
                                  CHECK(destroyed);
                                  co_await flow.nextFrame();
                                  co_await root.complete(value);
                              }));
    memory.onInput = [&](Widget&)
    {
        dispatching = true;
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.uiPosition = {30, 30};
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

TEST_CASE("Posted input detaches before delivery and cancellation preserves completed operations", "[ui][coroutine][cancellation]")
{
    bool queued{ };
    SECTION("cancel a waiting receiver") { }
    SECTION("cancel after a value was posted") { queued = true; }
    boost::asio::io_context context;
    UiInput<int> input;
    int result{ };
    bool cleaned{ };
    auto start = [&](boost::asio::executor_arg_t, boost::asio::any_io_executor) -> boost::cobalt::promise<void>
    {
        UiScopeExit cleanup([&]
            {
                cleaned = true;
            });
        result = co_await input.wait();
    };
    auto running = start(boost::asio::executor_arg, context.get_executor());
    context.poll();
    REQUIRE(input.waiting());
    if (queued)
    {
        CHECK(input.offer(17));
        CHECK_FALSE(input.waiting());
        CHECK_FALSE(input.offer(18));
        CHECK_FALSE(cleaned);
    }
    running.cancel();
    CHECK_FALSE(input.waiting());
    context.restart();
    context.run();
    CHECK(running.ready());
    CHECK(cleaned);
    if (queued)
    {
        CHECK_NOTHROW(running.get());
        CHECK(result == 17);
    }
    else
        CHECK_THROWS_AS(running.get(), boost::system::system_error);
}

TEST_CASE("Action failure propagates after detaching the screen", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "failure");
    view.onOpen(ui::co_invoke(
        [](UiFlow flow) -> UiTask<void>
        {
            co_await flow.nextFrame();
            throw std::runtime_error("action failed");
        }));
    auto application = [&]() -> UiTask<void>
    {
        CHECK_THROWS_WITH(co_await ui.run(view), "action failed");
        CHECK_FALSE(ui.ownsInput(view));
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Hover retargets and cancels without occupying the foreground gate", "[ui][coroutine][actions]")
{
    TestPointer pointer;
    pointer.move(20, 20);
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "hover");
    auto* first = root.addChild<Widget>();
    auto* second = root.addChild<Widget>();
    first->setSize(50, 50);
    second->setPosition(60, 0);
    second->setSize(50, 50);
    int entered{}, exited{};
    const auto effect = ui::co_invoke([&](UiFlow flow) -> UiTask<void> {
        ++entered;
        UiScopeExit leave([&] { ++exited; });
        for (;;)
        {
            co_await flow.nextFrame();
        }
    });
    root.onHover(*first, effect);
    root.onHover(*second, effect);
    memory.onPresent = [&] {
        if (entered == 1)
        {
            pointer.move(80, 20);
        }
    };
    memory.onInput = [&](Widget &) {
        if (entered != 2)
        {
            return;
        }
        CHECK(exited == 1);
        CHECK(root.activate(ui::co_invoke([&](UiFlow flow) -> UiTask<void> {
            co_await flow.nextFrame();
            CHECK(exited == 1);
            co_await root.complete(4);
        })));
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(root) == 4);
        CHECK(entered == 2);
        CHECK(exited == 2);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Delayed hover follows keyboard focus and releases rebuilt targets", "[ui][coroutine][actions]")
{
    TestPointer pointer;
    pointer.move(20, 20);
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "delayed hover");
    int waiting{ }, shown{ }, released{ }, stage{ };
    const auto addTarget = [&](int id, SDL_Rect frame)
    {
        auto* target = root.addChild<UiRegion>();
        target->setFrame(frame);
        root.onHover(*target,
            ui::co_invoke(
                [&, id](UiFlow flow) -> UiTask<void>
                {
                    UiScopeExit clear(
                        [&]
                        {
                            CHECK(flow.ownsInput(root));
                            ++released;
                        });
                    waiting = id;
                    co_await flow.delay(id == 1 ? 1h : 1ms);
                    shown = id;
                    if (id == 3)
                    {
                        co_await root.complete(id);
                    }
                    for (;;)
                    {
                        co_await flow.nextFrame();
                    }
                }));
    };
    addTarget(1, { 0, 0, 50, 50 });
    addTarget(2, { 60, 0, 50, 50 });
    memory.onInput = [&](Widget&)
    {
        if (stage == 0 && waiting == 1)
        {
            root.focusChild(1);
            EngineEvent key{ };
            key.type = EVENT_KEY_DOWN;
            key.key.key = SDLK_RIGHT;
            root.dispatchInput(key);
            ++stage;
        }
        else if (stage == 1 && shown == 2)
        {
            CHECK(released == 1);
            CHECK(root.activate(ui::co_invoke(
                [&](UiFlow) -> UiTask<void>
                {
                    root.clearChilds();
                    addTarget(3, { 60, 0, 50, 50 });
                    root.focusChild(0);
                    co_return;
                })));
            ++stage;
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 3);
        CHECK(shown == 3);
        CHECK(released == 3);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Shutdown unwinds an action before detaching its screen", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "cancel");
    bool started{}, cleaned{};
    view.onOpen(ui::co_invoke(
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
                co_await flow.nextFrame();
        }));
    memory.onPresent = [&]
    {
        if (started)
            session.requestShutdown();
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

TEST_CASE("An action can complete its screen while a passive overlay covers it", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "root"), overlay(memory, "overlay");
    root.onOpen(ui::co_invoke(
        [&](UiFlow flow) -> UiTask<void>
        {
            auto modal = flow.open(overlay);
            co_await flow.nextFrame();
            CHECK(flow.ownsInput(overlay));
            co_await root.complete(4);
        }));
    auto application = [&]() -> UiTask<void> { CHECK(co_await ui.run(root) == 4); };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(session.inputOwner() == nullptr);
}

TEST_CASE("SDL termination before the first tick unwinds deferred UI work", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    int started{ }, destroyed{ };
    auto application = [&]() -> UiTask<void>
    {
        ++started;
        UiScopeExit cleanup([&]
            {
                ++destroyed;
            });
        co_await UiLoop::current().delay(1h);
    };
    session.start(application(), application());
    CHECK(started == 0);
    session.stop();
    CHECK(started == 2);
    CHECK(destroyed == 2);
    CHECK(memory.frames == 0);
}

TEST_CASE("SDL input batches let posted actions run between events", "[ui][coroutine][input]")
{
    MemoryUi memory;
    auto driver = memory.driver();
    int pending = 2;
    bool actionCompleted{ };
    driver.inputPending = [&]
    {
        return pending != 0;
    };
    driver.dispatchInput = [&](Widget*, bool, std::uint64_t)
    {
        if (pending == 2)
        {
            boost::asio::post(UiLoop::current().executor(), [&]
                {
                    actionCompleted = true;
                });
        }
        else if (pending == 1)
        {
            CHECK(actionCompleted);
            CHECK(memory.frames == 0);
        }
        if (pending)
        {
            --pending;
        }
    };
    UiSession session(std::move(driver), 1ms);
    auto application = [&]() -> UiTask<void>
    {
        co_await UiLoop::current().nextFrame();
    };
    runUi(session, application(), application());
    CHECK(pending == 0);
}
