#include "UiRegion.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>

using namespace UiTests;
using namespace std::chrono_literals;

namespace
{
bool traced(const UiDiagnostics& diagnostics, UiDecision decision, UiInputGate gate = UiInputGate::Ready)
{
    return std::ranges::any_of(diagnostics.trace(), [=](const auto& entry)
        {
            return entry.decision == decision && entry.gate == gate;
        });
}

PointerEvent press()
{
    PointerEvent event;
    event.phase = PointerPhase::ButtonDown;
    event.button = SDL_BUTTON_LEFT;
    event.pointerId = 7;
    event.uiPosition = { 30, 30 };
    return event;
}
}    //namespace

TEST_CASE("Diagnostics explain readiness, foreground work, modal ownership and restored focus", "[ui][diagnostics]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    auto& diagnostics = session.diagnostics();
    diagnostics.setEnabled(true);
    TestView screen(memory, "parent"), dialog(memory, "dialog");
    Widget passive;
    auto* button = screen.addChild<UiRegion>();
    button->setFrame({ 20, 20, 100, 40 }).focus();
    bool busySeen{ }, dialogSeen{ }, restored{ };
    screen.onClick(*button, [&](UiFlow flow) -> UiTask<void>
        {
            CHECK(session.inputGate(&screen) == UiInputGate::Busy);
            CHECK_FALSE(screen.activate([]
                {
                }));
            CHECK(traced(diagnostics, UiDecision::ActionRejected, UiInputGate::Busy));
            busySeen = true;
            co_await flow.run(dialog);
            CHECK(session.inputOwner() == &screen);
            CHECK(screen.focusedChild() == button);
            CHECK(session.inputGate(&screen) == UiInputGate::AwaitingPresentation);
            co_await flow.nextFrame();
            restored = true;
        });
    memory.onInput = [&](Widget& owner)
    {
        if (&owner == &dialog)
        {
            const auto state = diagnostics.snapshot();
            CHECK(state.presentations.size() == 3);
            CHECK_FALSE(state.presentations[0].system);
            CHECK_FALSE(state.presentations[0].modal);
            CHECK(state.presentations[1].modal);
            CHECK(state.presentations[2].modal);
            CHECK(session.inputGate(&screen) == UiInputGate::Covered);
            CHECK_FALSE(screen.activate([]
                {
                }));
            CHECK(traced(diagnostics, UiDecision::ActionRejected, UiInputGate::Covered));
            diagnostics.select(state.presentations.back().path);
            dialogSeen = true;
            dialog.answer(1);
        }
        else if (restored)
        {
            CHECK(session.inputGate(&screen) == UiInputGate::Ready);
            const auto state = diagnostics.snapshot();
            CHECK(state.focus.ends_with("/0"));
            CHECK(diagnostics.selectedPath().empty());
            screen.answer(9);
        }
        else
        {
            auto event = press();
            owner.dispatchPointerEvent(event);
            const auto state = diagnostics.snapshot();
            REQUIRE(state.pointer.has_value());
            CHECK(state.pointer->pointerId == 7);
            CHECK(state.capture.ends_with("/0"));
            event.phase = PointerPhase::ButtonUp;
            owner.dispatchPointerEvent(event);
        }
    };
    auto readiness = [&]() -> UiTask<void>
    {
        CHECK(session.inputGate(&screen) == UiInputGate::AwaitingPresentation);
        CHECK_FALSE(diagnostics.snapshot().presentations.front().presented);
        CHECK_FALSE(screen.activate([]
            {
            }));
        CHECK(traced(diagnostics, UiDecision::ActionRejected, UiInputGate::AwaitingPresentation));
        co_return;
    };
    auto application = [&]() -> UiTask<void>
    {
        auto decoration = ui.openWithoutInput(passive);
        CHECK(co_await ui.run(screen, readiness()) == 9);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(busySeen);
    CHECK(dialogSeen);
    CHECK(restored);
    CHECK(traced(diagnostics, UiDecision::OwnerChanged));
    CHECK(diagnostics.snapshot().controls.empty());
}

TEST_CASE("Diagnostics identify disabled controls and safely forget removed selections and captures", "[ui][diagnostics][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    auto& diagnostics = session.diagnostics();
    diagnostics.setEnabled(true);

    struct Screen : TestView
    {
        using TestView::TestView;
        std::uint64_t revision{ };
        bool changeOnInput{ };

        std::uint64_t controlLayoutRevision() const override { return revision; }

        PointerResult onPointerEvent(const PointerEvent& event) override
        {
            if (changeOnInput && event.phase == PointerPhase::Motion)
            {
                ++revision;
            }
            return PointerResult::Ignored;
        }
    } screen(memory, "capture");

    struct Drag : UiRegion
    {
        PointerResult onPointerEvent(const PointerEvent& event) override
        {
            if (event.phase == PointerPhase::Motion)
            {
                return PointerResult::Ignored;
            }
            return UiRegion::onPointerEvent(event);
        }
    };

    auto* button = screen.addChild<Drag>();
    button->setFrame({ 20, 20, 100, 40 }).setEnabled(false);
    int stage{ };
    memory.onInput = [&](Widget& owner)
    {
        if (stage++ == 0)
        {
            owner.dispatchPointerEvent(press());
            CHECK(traced(diagnostics, UiDecision::DisabledControl));
            const auto state = diagnostics.snapshot();
            CHECK_FALSE(state.controls.back().enabled);
            CHECK(state.controls.front().type == "Screen");
            CHECK(state.controls.back().type == "Drag");
            button->setEnabled(true);
            owner.dispatchPointerEvent(press());
            diagnostics.select(diagnostics.snapshot().capture);
            screen.changeOnInput = true;
            auto motion = press();
            motion.phase = PointerPhase::Motion;
            owner.dispatchPointerEvent(motion);
        }
        else
        {
            CHECK(traced(diagnostics, UiDecision::CaptureLayoutChanged));
            owner.dispatchPointerEvent(press());
            CHECK(diagnostics.snapshot().pointer.has_value());
            // 測試驅動在分派外移除，符合正式動作的樹修改邊界。
            screen.activate([&]
                {
                    // accept 先取消擷取；再擷取一次以驗證移除的原因。
                    screen.dispatchPointerEvent(press());
                    screen.removeChild(*button);
                    CHECK(traced(diagnostics, UiDecision::CaptureRemoved));
                    CHECK(diagnostics.snapshot().capture == "none");
                    CHECK(diagnostics.selectedPath().empty());
                    return screen.complete(3);
                });
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 3);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Disabled diagnostics collect no trace and reserve only their own debug keys", "[ui][diagnostics]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    auto& diagnostics = session.diagnostics();
    SDL_Event event{ };
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_RETURN;
    CHECK_FALSE(diagnostics.handleKey(event));
    UiDiagnostics::record(UiDecision::ActionRejected);
    CHECK(diagnostics.trace().empty());
    CHECK(diagnostics.snapshot().controls.empty());
    event.key.key = SDLK_F10;
    CHECK(diagnostics.handleKey(event));
    CHECK(diagnostics.enabled());
    for (int i = 0; i < 80; ++i)
    {
        UiDiagnostics::record(UiDecision::InputRejected);
    }
    CHECK(diagnostics.trace().size() == 64);
    event.type = SDL_EVENT_KEY_UP;
    CHECK(diagnostics.handleKey(event));
    event.type = SDL_EVENT_KEY_DOWN;
    CHECK(diagnostics.handleKey(event));
    CHECK_FALSE(diagnostics.enabled());
    CHECK(diagnostics.trace().empty());
    UiDiagnostics::record(UiDecision::ActionRejected);
    CHECK(diagnostics.trace().empty());
    UiFlow ui(session);
    TestView screen(memory, "ordinary input");
    memory.onInput = [](Widget& owner)
    {
        SDL_Event confirm{ };
        confirm.type = SDL_EVENT_KEY_UP;
        confirm.key.key = SDLK_RETURN;
        owner.dispatchInput(confirm);
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 42);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(screen.confirms == 1);
    CHECK(diagnostics.trace().empty());
}
