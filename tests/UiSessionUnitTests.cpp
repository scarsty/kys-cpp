#include "UiFlow.h"
#include "BattleInbox.h"
#include "Widget.h"
#include "UiScrollState.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/catch_approx.hpp>
#include <chrono>
#include <string>

using namespace std::chrono_literals;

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
    auto flow = [&]() -> UiTask<void>
    {
        auto main = ui.show(parent);
        {
            auto visible = ui.showWithoutInput(decoration);
            auto moved = std::move(visible);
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
        auto screen = ui.show(view);
        CHECK(co_await screen.waitFor(view.decisions()) == 1);
        ++received;
        for (int frame = 0; frame < 2; ++frame)
        {
            co_await ui.nextFrame();
        }
        CHECK(published == 1);
        CHECK(view.decisions().publish(99) == UiPublishResult::Ignored);
        CHECK(co_await screen.waitFor(view.decisions()) == 2);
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
            auto screen = systemUi.show(prompt);
            auto decoration = systemUi.showWithoutInput(systemDecoration);
            CHECK(co_await systemUi.choose(systemChild) == 9);
            CHECK(co_await screen.waitFor(prompt.decisions()) == 0);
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
                CHECK((memory.drawn
                       == std::vector<std::string>{ "parent", "late", "system", "system decoration", "system child" }));
            }
            else if (session.inputOwner() == &prompt)
            {
                promptCoveredLate = true;
                CHECK((memory.drawn == std::vector<std::string>{ "parent", "late", "system", "system decoration" }));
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
    auto flow = [&]() -> UiTask<void>
    {
        auto content = ui.show(parent);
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
        auto screen = ui.show(view);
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

TEST_CASE("Battle inbox accepts Resume while simulation ticks are disabled", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView log(memory, "log");
    bool paused = true;
    memory.onInput = [&](Widget&)
    {
        if (paused)
        {
            log.decisions().publish(1);
        }
    };
    auto flow = [&]() -> UiTask<void>
    {
        auto screen = ui.show(log);
        BattleInbox<int> inbox([&]
                               {
                                   return !paused;
                               });
        CHECK(std::get<int>(co_await inbox.waitFor(screen, log.decisions())) == 1);
        paused = false;
        for (int i = 0; i < 3; ++i)
        {
            CHECK(std::holds_alternative<BattleFrameTick>(co_await inbox.waitFor(screen, log.decisions())));
        }
    };
    session.run(flow(), waitForShutdown(ui));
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

    auto selected = std::make_shared<InputControl>();
    auto editing = std::make_shared<InputControl>();
    root.addChild(selected);
    root.addChild(editing);
    root.forceActiveChild(0);
    root.focus = editing.get();

    EngineEvent event{ };
    event.type = EVENT_KEY_DOWN;
    event.key.key = K_RIGHT;
    root.dispatchInput(event);
    root.tickInputState();
    CHECK(editing->keys == 1);
    CHECK(editing->ticks == 1);
    CHECK(selected->keys == 0);
    CHECK(selected->ticks == 0);
    CHECK(root.textInputTarget() == editing.get());
    CHECK(root.getActiveChildIndex() == 0);

    event.type = EVENT_KEY_UP;
    event.key.key = K_RETURN;
    root.dispatchInput(event);
    CHECK(editing->confirms == 1);
    CHECK(root.confirms == 0);

    root.focus = selected.get();
    root.dispatchInput(event);
    CHECK(selected->confirms == 1);
    CHECK(editing->confirms == 1);
    CHECK(root.textInputTarget() == selected.get());
}

TEST_CASE("Removing a captured child updates the tree and consumes the activation", "[ui][coroutine][session][pointer]")
{
    MemoryUi memory;
    TestView parent(memory, "parent");
    bool destroyed{ };
    struct RemovingView : TestView
    {
        using TestView::TestView;
        bool* destroyed{ };
        ~RemovingView() override
        {
            *destroyed = true;
        }
        std::function<void()> remove;
        bool onConfirm() override
        {
            remove();
            CHECK_FALSE(*destroyed);
            return false;
        }
    };
    auto child = std::make_shared<RemovingView>(memory, "child");
    child->destroyed = &destroyed;
    child->setSize(50, 50);
    parent.addChild(child);
    child->remove = [&]
    {
        parent.removeChild(parent.getChild(0));
        CHECK(parent.getChildCount() == 0);
    };
    child.reset();
    PointerEvent event;
    event.source = PointerSource::Mouse;
    event.button = SDL_BUTTON_LEFT;
    event.uiPosition = { 30, 30 };
    event.phase = PointerPhase::ButtonDown;
    parent.dispatchPointerEvent(event);
    event.phase = PointerPhase::ButtonUp;
    parent.dispatchPointerEvent(event);
    CHECK(parent.getChildCount() == 0);
    CHECK(destroyed);
    CHECK(parent.confirms == 0);
}

TEST_CASE("Expiring visual children are removed once without blocking presentation", "[ui][coroutine][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView parent(memory, "parent");
    auto child = std::make_shared<TestView>(memory, "brief");
    child->setStayFrame(1);
    parent.addChild(child);
    auto flow = [&]() -> UiTask<void>
    {
        auto screen = ui.show(parent);
        for (int frame = 0; frame < 4; ++frame)
        {
            co_await ui.nextFrame();
        }
        CHECK(parent.getChildCount() == 0);
        CHECK(child->parent() == nullptr);
    };
    session.run(flow(), waitForShutdown(ui));
    CHECK(memory.frames == 4);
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
