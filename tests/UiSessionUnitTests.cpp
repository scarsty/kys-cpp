#include "UiChoiceList.h"
#include "UiControls.h"
#include "UiFlow.h"
#include "UiGestures.h"
#include "UiScreen.h"
#include "UiScrollState.h"
#include "Widget.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <chrono>
#include <string>

using namespace std::chrono_literals;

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

TEST_CASE("A child consumes navigation without changing unrelated event propagation", "[ui][interactions]")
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
        void onEvent(EngineEvent &) override
        {
            ++raw;
        }
    } parent;
    auto area = parent.addChild<UiScrollArea>();
    area->layout({0, 0, 100, 100}, {100, 1000});
    parent.forceActiveChild(0);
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
    CHECK(parent.raw == 1);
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
    CHECK(gesture.previewVisible(451));
    event.phase = PointerPhase::ButtonUp;
    CHECK(gesture.process(event, first, 451).action == UiPressResult::PreviewReleased);
    CHECK(gesture.pressed().empty());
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
            .present = [this]
            {
                if (++frames > 100)
                {
                    throw std::runtime_error("UI did not finish");
                }
                onPresent();
            },
            .pumpEvents = []
            {
            },
            .resetPrimaryPointer = []
            {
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
            .dispatchInput = [this](Widget* view, bool interactive, std::uint64_t) -> std::optional<QueuedSdlEvent>
            {
                if (interactive)
                {
                    onInput(*view);
                }
                return { };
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

class TestView : public Widget
{
public:
    using Decision = int;
    TestView(MemoryUi& memory, std::string name) : memory_(memory), name_(std::move(name))
    {
    }
    UiOutput<int>& decisions()
    {
        return output_;
    }
    void draw() override
    {
        memory_.drawn.push_back(name_);
    }
    void onPointerInputReset() override
    {
        ++resets;
    }
    bool onConfirm() override
    {
        ++confirms;
        return output_.publish(42) == UiPublishResult::Accepted;
    }
    int resets{ };
    int confirms{ };

private:
    MemoryUi& memory_;
    std::string name_;
    UiOutput<int> output_;
};
}    //namespace

TEST_CASE("Shared focus skips disabled controls and slider navigation clamps its value", "[ui][interactions]")
{
    UiFocusGroup group;
    auto first = group.addChild<UiRegion>();
    auto disabled = group.addChild<UiRegion>();
    auto last = group.addChild<UiSlider>();
    disabled->setEnabled(false);
    group.forceActiveChild(0);
    CHECK(group.onNavigate({UiNavigation::Next}));
    CHECK(group.getActiveChildIndex() == 2);
    last->setValue(98);
    CHECK(last->onNavigate({UiNavigation::Right}));
    CHECK(last->value() == 100);
    last->setValue(2);
    last->onNavigate({UiNavigation::Left});
    CHECK(last->value() == 0);
    CHECK(group.onNavigate({UiNavigation::Next}));
    CHECK(group.getActiveChildIndex() == 0);
    UiChoice choice(3);
    choice.onConfirm();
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
    memory.onInput = [&](Widget &) { dialog.complete(7); };
    auto flow = [&]() -> UiTask<void> {
        auto world = ui.open(scene);
        CHECK(co_await ui.run(dialog) == 7);
    };
    session.run(flow(), waitForShutdown(ui));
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
        child.decisions().publish(7);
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
    session.run(flow(), waitForShutdown(ui));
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
    CHECK(view.decisions().publish(99) == UiPublishResult::Ignored);
    memory.onInput = [&](Widget&)
    {
        CHECK(view.decisions().publish(++published) == UiPublishResult::Accepted);
        CHECK(received == published - 1);
        CHECK(view.decisions().publish(99) == UiPublishResult::Ignored);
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
        CHECK(view.decisions().publish(99) == UiPublishResult::Ignored);
        CHECK(co_await ui.run(view) == 2);
        ++received;
    };
    session.run(flow(), waitForShutdown(ui));
    CHECK(received == 2);
    CHECK(view.decisions().publish(99) == UiPublishResult::Ignored);
}

TEST_CASE("Shutdown wins a queued decision and unwinds its presentation", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "view");
    bool resumed{ };
    memory.onInput = [&](Widget&)
    {
        view.decisions().publish(7);
        session.requestShutdown();
    };
    auto flow = [&]() -> UiTask<void>
    {
        co_await ui.choose(view);
        resumed = true;
    };
    session.run(flow(), waitForShutdown(ui));
    CHECK_FALSE(resumed);
    CHECK(session.inputOwner() == nullptr);
    CHECK(view.decisions().publish(7) == UiPublishResult::Ignored);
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
                systemChild.decisions().publish(9);
            }
        }
        else if (&view == &prompt)
        {
            prompt.decisions().publish(0);
        }
        else
        {
            CHECK(&view == &late);
            late.decisions().publish(8);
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
    session.run(flow(), system());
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
    SECTION("System workflow returns unexpectedly")
    {
        finish = Finish::SystemReturn;
        expectedError = "System service exited";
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
        session.run(application(), system());
    }
    else
    {
        CHECK_THROWS_WITH(session.run(application(), system()), expectedError);
    }
    CHECK(applicationDestroyed);
    CHECK(systemDestroyed);
    CHECK(session.inputOwner() == nullptr);
}

TEST_CASE("Paused updates leave Resume actionable and run once per rendered frame", "[ui][coroutine][updates]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiScreen<int> screen;
    bool paused = true;
    int steps{}, updates{}, previousFrame{};
    screen.onUpdate(ui::co_invoke(
        [&](UiFlow) -> UiTask<void>
        {
            CHECK(memory.frames > previousFrame);
            previousFrame = memory.frames;
            ++updates;
            if (!paused && ++steps == 3)
                screen.complete(steps);
            co_return;
        }));
    screen.onClick(screen, ui::co_invoke(
                               [&](UiFlow) -> UiTask<void>
                               {
                                   CHECK(paused);
                                   CHECK(steps == 0);
                                   paused = false;
                                   co_return;
                               }));
    memory.onInput = [&](Widget& view)
    {
        if (paused && updates >= 3)
        {
            EngineEvent event{};
            event.type = EVENT_KEY_UP;
            event.key.key = K_RETURN;
            view.dispatchInput(event);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 3);
    };
    session.run(application(), waitForShutdown(ui));
    CHECK(updates >= 6);
}

TEST_CASE("Updates and actions serialize across nested screens and frame waits", "[ui][coroutine][updates]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiScreen<int> parent, child;
    int updates{}, actions{};
    bool updating{}, childClosed{};
    parent.onUpdate(ui::co_invoke(
        [&](UiFlow flow) -> UiTask<void>
        {
            CHECK(actions == 0);
            CHECK_FALSE(updating);
            updating = true;
            ++updates;
            if (updates == 1)
            {
                CHECK(co_await flow.run(child) == 5);
                childClosed = true;
                co_await flow.nextFrame();
            }
            updating = false;
        }));
    parent.onClick(parent, ui::co_invoke(
                               [&](UiFlow flow) -> UiTask<void>
                               {
                                   CHECK(childClosed);
                                   CHECK_FALSE(updating);
                                   ++actions;
                                   const int before = updates;
                                   for (int i = 0; i < 3; ++i)
                                       co_await flow.nextFrame();
                                   CHECK(updates == before);
                                   parent.complete(7);
                               }));
    memory.onInput = [&](Widget& view)
    {
        if (&view == &child)
        {
            CHECK(updating);
            CHECK(updates == 1);
            child.complete(5);
        }
        else
        {
            CHECK(&view == &parent);
            EngineEvent event{};
            event.type = EVENT_KEY_UP;
            event.key.key = K_RETURN;
            view.dispatchInput(event);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(parent) == 7);
    };
    session.run(application(), waitForShutdown(ui));
    CHECK(actions == 1);
}

TEST_CASE("Instant updates preserve slider capture across rendered frames", "[ui][coroutine][updates]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiScreen<int> screen;
    auto slider = screen.addChild<UiSlider>();
    slider->layoutTrack({0, 0, 100, 30}, 0, 100);
    int updates{}, stage{}, previousFrame{};
    screen.onUpdate(ui::co_invoke(
        [&](UiFlow) -> UiTask<void>
        {
            ++updates;
            co_return;
        }));
    memory.onInput = [&](Widget& view)
    {
        if (memory.frames == previousFrame)
            return;
        previousFrame = memory.frames;
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.insidePresent = true;
        event.uiPosition = {float(stage == 0 ? 25 : 90), 15};
        event.phase = stage == 0   ? PointerPhase::ButtonDown
                      : stage == 3 ? PointerPhase::ButtonUp
                                   : PointerPhase::Motion;
        view.dispatchPointerEvent(event);
        if (++stage == 4)
            screen.complete(slider->value());
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 90);
    };
    session.run(application(), waitForShutdown(ui));
    CHECK(updates >= 3);
}

TEST_CASE("An update that rebuilds controls reacquires input before accepting another action",
          "[ui][coroutine][updates]")
{
    MemoryUi memory;
    int acquisitions{};
    auto driver = memory.driver();
    driver.acquireInput = [&]
    {
        ++acquisitions;
    };
    UiSession session(std::move(driver), 1ms);
    UiFlow ui(session);
    UiScreen<int> screen;
    bool rebuild{}, rebuilt{};
    int previousAcquisitions{};
    screen.onUpdate(ui::co_invoke(
        [&](UiFlow) -> UiTask<void>
        {
            if (rebuild)
            {
                screen.addChild<Widget>();
                rebuild = false;
                rebuilt = true;
            }
            co_return;
        }));
    memory.onInput = [&](Widget&)
    {
        if (rebuilt)
        {
            CHECK(acquisitions == previousAcquisitions + 1);
            screen.complete(1);
        }
        else if (!rebuild)
        {
            previousAcquisitions = acquisitions;
            rebuild = true;
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 1);
    };
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("Shutdown cancels and joins a suspended update before detaching", "[ui][coroutine][updates]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    UiScreen<int> screen;
    bool started{}, cleaned{};
    screen.onUpdate(ui::co_invoke(
        [&](UiFlow flow) -> UiTask<void>
        {
            started = true;
            try
            {
                for (;;)
                    co_await flow.nextFrame();
            }
            catch (const asio::system_error& error)
            {
                CHECK(error.code() == asio::error::operation_aborted);
            }
            co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
            co_await flow.delay(1ms);
            CHECK(ui.ownsInput(screen));
            cleaned = true;
        }));
    memory.onPresent = [&]
    {
        if (started)
            session.requestShutdown();
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK_THROWS_AS(co_await ui.run(screen), asio::system_error);
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(screen));
    };
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("Keyboard, held input and text entry follow focus independently of visual selection",
          "[ui][coroutine][session][input]")
{
    struct InputControl : Widget
    {
        int keys{ };
        int ticks{ };
        int confirms{ };

        void onEvent(EngineEvent&) override
        {
            ++keys;
        }

        void onInputStateTick() override
        {
            ++ticks;
        }

        bool onConfirm() override
        {
            ++confirms;
            return true;
        }

        std::optional<SDL_Rect> textInputArea() const override
        {
            return SDL_Rect{ 0, 0, 100, 20 };
        }
    };

    struct InputContainer : Widget
    {
        Widget* focus{ };
        int confirms{ };

        Widget* focusedChild() override
        {
            return focus;
        }

        bool onConfirm() override
        {
            ++confirms;
            return true;
        }
    } root;

    auto* selected = root.addChild<InputControl>();
    auto* editing = root.addChild<InputControl>();
    root.forceActiveChild(0);
    root.focus = editing;

    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = K_RIGHT;
    root.dispatchInput(event);
    root.tickInputState();
    CHECK(editing->keys == 1);
    CHECK(editing->ticks == 1);
    CHECK(selected->keys == 0);
    CHECK(selected->ticks == 0);
    CHECK(root.textInputTarget() == editing);
    CHECK(root.getActiveChildIndex() == 0);

    event.type = EVENT_KEY_UP;
    event.key.key = K_RETURN;
    root.dispatchInput(event);
    CHECK(editing->confirms == 1);
    CHECK(root.confirms == 0);

    root.focus = selected;
    root.dispatchInput(event);
    CHECK(selected->confirms == 1);
    CHECK(editing->confirms == 1);
    CHECK(root.textInputTarget() == selected);
}

TEST_CASE("Activation acquisition rejects old holds and clears disconnected gamepads", "[ui][coroutine][session][input]")
{
    UiActivationGate gate;
    SDL_Event event{ };
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_RETURN;
    CHECK(gate.observe(event, true));
    gate.acquire();
    CHECK_FALSE(gate.released());
    event.type = SDL_EVENT_KEY_UP;
    CHECK_FALSE(gate.observe(event, true));
    CHECK(gate.released());
    event.type = SDL_EVENT_KEY_DOWN;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_KEY_UP;
    CHECK(gate.observe(event, true));
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.which = 5;
    event.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
    CHECK(gate.observe(event, true));
    gate.acquire();
    CHECK_FALSE(gate.released());
    gate.removeGamepad(5);
    CHECK(gate.released());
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
        view.decisions().publish(9);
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
    session.run(application(), waitForShutdown(ui));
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
                parent.decisions().publish(7);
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
            child.decisions().publish(3);
        }
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(parent) == 7);
        CHECK(afterDialog);
    };
    session.run(application(), waitForShutdown(ui));
    CHECK(parentInputs == 1);
}

TEST_CASE("Closing joins screen work before detaching the view", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "work");
    bool started{}, cleaned{};
    view.onOpen(ui::co_invoke(
        [&](UiFlow flow) -> UiTask<void>
        {
            UiScopeExit cleanup(
                [&]
                {
                    CHECK(ui.ownsInput(view));
                    cleaned = true;
                });
            started = true;
            for (;;)
                co_await flow.nextFrame();
        }));
    memory.onPresent = [&]
    {
        if (started)
            view.decisions().publish(1);
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(view) == 1);
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    session.run(application(), waitForShutdown(ui));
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
                                  root.decisions().publish(value);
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
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("Output waits disconnect before delivery and preserve cancellation", "[ui][coroutine][cancellation]")
{
    enum class Finish
    {
        Value,
        CancelWaiting,
        CancelQueued
    };
    Finish finish{ };
    SECTION("A value resumes the waiter")
    {
        finish = Finish::Value;
    }
    SECTION("Cancellation resumes a suspended waiter")
    {
        finish = Finish::CancelWaiting;
    }
    SECTION("Cancellation wins over a queued value")
    {
        finish = Finish::CancelQueued;
    }

    asio::io_context context;
    asio::cancellation_signal cancellation;
    UiOutput<int> output;
    int result{ };
    bool destroyed{ };
    bool rebound{ };
    std::exception_ptr failure;
    auto wait = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                destroyed = true;
            });
        result = co_await uiAwaitOutput(output);
    };
    asio::co_spawn(context, wait(),
                   asio::bind_cancellation_slot(cancellation.slot(),
                                                [&](std::exception_ptr error)
                                                {
                                                    failure = error;
                                                }));
    context.poll();
    REQUIRE(output.binding().accept);
    if (finish != Finish::CancelWaiting)
    {
        CHECK(output.publish(17) == UiPublishResult::Accepted);
        CHECK_FALSE(output.binding().accept);
        CHECK(output.publish(18) == UiPublishResult::Ignored);
        CHECK_FALSE(destroyed);
    }
    if (finish != Finish::Value)
    {
        cancellation.emit(asio::cancellation_type::all);
        CHECK_FALSE(output.binding().accept);
    }
    else
    {
        output.binding().accept = [&](int)
        {
            rebound = true;
            return true;
        };
    }
    context.restart();
    context.run();
    CHECK(destroyed);
    if (finish == Finish::Value)
    {
        CHECK_FALSE(failure);
        CHECK(result == 17);
        CHECK(output.publish(19) == UiPublishResult::Accepted);
        CHECK(rebound);
    }
    else
    {
        CHECK_FALSE(output.binding().accept);
        REQUIRE(failure);
        try
        {
            std::rethrow_exception(failure);
        } catch (const asio::system_error& error)
        {
            CHECK(error.code() == asio::error::operation_aborted);
        }
        CHECK(result == 0);
    }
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
    session.run(application(), waitForShutdown(ui));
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
            root.decisions().publish(4);
        })));
    };
    auto application = [&]() -> UiTask<void> {
        CHECK(co_await ui.run(root) == 4);
        CHECK(entered == 2);
        CHECK(exited == 2);
    };
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("Hover changes during asynchronous cleanup restart only the latest target", "[ui][coroutine][actions]")
{
    int target{ };
    SECTION("Returning to the original target restarts its preview")
    {
        target = 1;
    }
    SECTION("Moving onward skips the intermediate target")
    {
        target = 3;
    }
    TestPointer pointer;
    pointer.move(20, 20);
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "hover cleanup");
    std::vector<int> entered;
    bool cleaning{ }, cleaned{ };
    int stage{ };
    for (int id = 1; id <= 3; ++id)
    {
        auto* control = root.addChild<Widget>();
        control->setPosition((id - 1) * 60, 0);
        control->setSize(50, 50);
        root.onHover(*control,
                     ui::co_invoke(
                         [&, id](UiFlow flow) -> UiTask<void>
                         {
                             entered.push_back(id);
                             if (entered.size() == 2)
                             {
                                 CHECK(cleaned);
                                 root.decisions().publish(9);
                                 co_return;
                             }
                             try
                             {
                                 for (;;)
                                 {
                                     co_await flow.nextFrame();
                                 }
                             } catch (const asio::system_error& error)
                             {
                                 CHECK(error.code() == asio::error::operation_aborted);
                             }
                             co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
                             cleaning = true;
                             co_await flow.nextFrame();
                             co_await flow.nextFrame();
                             CHECK(flow.ownsInput(root));
                             cleaned = true;
                         }));
    }
    memory.onPresent = [&]
    {
        if (!entered.empty() && stage == 0)
        {
            pointer.move(80, 20);
            ++stage;
        }
        else if (cleaning && stage == 1)
        {
            pointer.move(float((target - 1) * 60 + 20), 20);
            ++stage;
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 9);
        CHECK(entered == std::vector<int>({ 1, target }));
        CHECK(stage == 2);
    };
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("A screen decision does not hide an asynchronous cleanup failure", "[ui][coroutine][actions]")
{
    bool hover{ };
    SECTION("An action fails during cleanup")
    {
        hover = false;
    }
    SECTION("A hover preview fails during cleanup")
    {
        hover = true;
    }
    TestPointer pointer;
    pointer.move(20, 20);
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "failed cleanup");
    view.setSize(50, 50);
    bool started{ }, cleaned{ };
    auto action = ui::co_invoke(
        [&](UiFlow flow) -> UiTask<void>
        {
            started = true;
            try
            {
                for (;;)
                {
                    co_await flow.nextFrame();
                }
            } catch (const asio::system_error& error)
            {
                CHECK(error.code() == asio::error::operation_aborted);
            }
            co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
            co_await flow.delay(1ms);
            CHECK(flow.ownsInput(view));
            cleaned = true;
            throw std::runtime_error("cleanup failed");
        });
    if (hover)
    {
        view.onHover(view, action);
    }
    else
    {
        view.onOpen(action);
    }
    memory.onPresent = [&]
    {
        if (started)
        {
            view.decisions().publish(1);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK_THROWS_WITH(co_await ui.run(view), "cleanup failed");
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    session.run(application(), waitForShutdown(ui));
}

TEST_CASE("Shutdown waits for asynchronous action cleanup before detach", "[ui][coroutine][actions]")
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
            try
            {
                for (;;)
                    co_await flow.nextFrame();
            }
            catch (const asio::system_error& error)
            {
                CHECK(error.code() == asio::error::operation_aborted);
            }
            co_await asio::this_coro::reset_cancellation_state(asio::disable_cancellation());
            co_await flow.delay(1ms);
            CHECK(ui.ownsInput(view));
            cleaned = true;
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
        }
        catch (const asio::system_error& error)
        {
            CHECK(error.code() == asio::error::operation_aborted);
        }
        CHECK(cleaned);
        CHECK_FALSE(ui.ownsInput(view));
    };
    session.run(application(), waitForShutdown(ui));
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
            CHECK(root.decisions().publish(4) == UiPublishResult::Accepted);
        }));
    auto application = [&]() -> UiTask<void> { CHECK(co_await ui.run(root) == 4); };
    session.run(application(), waitForShutdown(ui));
    CHECK(session.inputOwner() == nullptr);
}
