#include "UiControls.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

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

TEST_CASE("Screen presentation hides covered controls but keeps their scene backgrounds",
    "[ui][coroutine][presentation]")
{
    struct Scene : Widget
    {
        int backgrounds{ }, foregrounds{ };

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
    auto flow = [&]() -> UiTask<void>
    {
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
    auto flow = [&]() -> UiTask<void>
    {
        auto main = ui.open(parent);
        {
            auto visible = ui.openWithoutInput(decoration);
            CHECK(ui.ownsInput(parent));
            CHECK(co_await ui.run(child) == 7);
            CHECK(ui.ownsInput(parent));
        }
        CHECK(session.ownsInput(parent));
        CHECK(parent.pointerCancels == 1);
    };
    runUi(session, flow(), waitForShutdown(ui));
    CHECK(session.inputOwner() == nullptr);
    CHECK(parent.pointerCancels == 2);
    CHECK(child.pointerCancels == 1);
    CHECK(decoration.pointerCancels == 0);
    CHECK(memory.dismissals == 2);
    CHECK(std::ranges::count(memory.drawn, "parent") == memory.frames);
    CHECK(std::ranges::count(memory.drawn, "decoration") == memory.frames);
    CHECK(std::ranges::count(memory.drawn, "child") == memory.frames);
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
        co_await systemUi.nextAnimationTick();
        {
            auto decoration = systemUi.openWithoutInput(systemDecoration);
            prompt.onOpen(
                [&](UiFlow flow) -> UiTask<void>
                {
                    CHECK(co_await flow.run(systemChild) == 9);
                });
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
                CHECK((memory.drawn == std::vector<std::string>{ "parent", "late", "system decoration", "system", "system child" }));
            }
            else if (session.inputOwner() == &prompt)
            {
                promptCoveredLate = true;
                CHECK((memory.drawn == std::vector<std::string>{ "parent", "late", "system decoration", "system" }));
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
    auto flow = [&]() -> UiTask<void>
    {
        auto content = ui.open(parent);
        for (int frame = 0; frame < 2; ++frame)
        {
            co_await ui.nextAnimationTick();
        }
        CHECK(co_await ui.run(late) == 8);
    };
    runUi(session, flow(), system());
    CHECK(childCoveredLate);
    CHECK(promptCoveredLate);
    CHECK(memory.dismissals == 4);
}

TEST_CASE("A system dialog keeps pointer capture while content opens and closes underneath",
    "[ui][coroutine][presentation][input]")
{
    MemoryUi memory;
    int inputResets{ };
    auto driver = memory.driver();
    driver.rejectHeldInput = [&] { ++inputResets; };
    UiSession session(std::move(driver), 1h);
    UiFlow ui(session);
    UiFlow systemUi(session, UiPriority::System);
    TestView background(memory, "background"), late(memory, "late"), prompt(memory, "prompt");
    auto* button = prompt.addChild<UiRegion>(UiRect{ 0, 0, 80, 40 });
    button->onClick(prompt.resultAction(7));
    UiInput<bool> pressed;
    int resetsAtPress{ };
    int stage{ };
    bool contentClosed{ };
    memory.onInput = [&](Widget& view)
    {
        REQUIRE(&view == &prompt);
        PointerEvent event;
        event.button = SDL_BUTTON_LEFT;
        event.uiPosition = { 20, 20 };
        event.insidePresent = true;
        if (stage == 0)
        {
            event.phase = PointerPhase::ButtonDown;
            view.dispatchPointerEvent(event);
            REQUIRE(button->getState() == Widget::NodePress);
            resetsAtPress = inputResets;
            ++stage;
            pressed.offer(true);
        }
        else if (stage == 1 && contentClosed)
        {
            event.phase = PointerPhase::ButtonUp;
            view.dispatchPointerEvent(event);
            ++stage;
        }
        else if (stage == 2)
        {
            prompt.answer(-1);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        auto world = ui.open(background);
        co_await pressed.wait();
        {
            auto content = ui.open(late);
            CHECK(button->getState() == Widget::NodePress);
            co_await content.presented();
        }
        CHECK(button->getState() == Widget::NodePress);
        CHECK(inputResets == resetsAtPress);
        CHECK(memory.dismissals == 0);
        contentClosed = true;
        co_await waitForShutdown(ui);
    };
    auto system = [&]() -> UiTask<void>
    {
        CHECK(co_await systemUi.run(prompt) == 7);
    };
    runUi(session, application(), system());
    CHECK(stage == 2);
}

TEST_CASE("Presentation and input advance on display frames between animation ticks",
    "[ui][coroutine][presentation][input]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1h);
    UiFlow ui(session);
    TestView message(memory, "message"), dialog(memory, "dialog");
    memory.onInput = [&](Widget& view)
    {
        CHECK(&view == &dialog);
        dialog.answer(8);
    };
    auto application = [&]() -> UiTask<void>
    {
        co_await ui.nextAnimationTick();
        REQUIRE(memory.frames == 1);
        {
            auto loading = ui.open(message);
            co_await loading.presented();
            CHECK(memory.frames == 2);
            CHECK(memory.drawn.back() == "message");
            co_await loading.presented();
            CHECK(memory.frames == 2);
        }
        CHECK(co_await ui.run(dialog) == 8);
        CHECK(memory.frames == 3);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("An action can complete its screen while a passive overlay covers it", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "root"), overlay(memory, "overlay");
    root.onOpen(
        [&](UiFlow flow) -> UiTask<void>
        {
            auto modal = flow.open(overlay);
            co_await flow.nextAnimationTick();
            CHECK(flow.ownsInput(overlay));
            co_await root.complete(4);
        });
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 4);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(session.inputOwner() == nullptr);
}
