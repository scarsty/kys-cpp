#include "UiRegion.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace UiTests;

namespace
{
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
    UiPoint previous_;
};
}    // namespace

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
    int entered{ }, exited{ };
    const auto effect = [&](UiFlow flow) -> UiTask<void>
    {
        ++entered;
        UiScopeExit leave([&]
            {
                ++exited;
            });
        for (;;)
        {
            co_await flow.nextAnimationTick();
        }
    };
    first->onHover(effect);
    second->onHover(effect);
    memory.onPresent = [&]
    {
        if (entered == 1)
        {
            pointer.move(80, 20);
        }
    };
    memory.onInput = [&](Widget&)
    {
        if (entered != 2)
        {
            return;
        }
        CHECK(exited == 1);
        CHECK(root.activate([&](UiFlow flow) -> UiTask<void>
            {
                co_await flow.nextAnimationTick();
                CHECK(exited == 1);
                co_await root.complete(4);
            }));
    };
    auto application = [&]() -> UiTask<void>
    {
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
    const auto addTarget = [&](int id, UiRect frame)
    {
        auto* target = root.addChild<UiRegion>();
        target->setFrame(frame);
        target->onHover(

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
                    co_await flow.nextAnimationTick();
                }
            });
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
            CHECK(root.activate(
                [&](UiFlow) -> UiTask<void>
                {
                    root.clearChilds();
                    addTarget(3, { 60, 0, 50, 50 });
                    root.focusChild(0);
                    co_return;
                }));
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

TEST_CASE("Restarting the same hover registration invalidates its previous activation", "[ui][coroutine][actions]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    Widget root;
    UiInput<bool> invoked;
    int calls{ };
    UiHoverAction action{
        ui::nextInteractionId(), [&]
        {
            ++calls;
            CHECK(invoked.offer(true));
        },
        1h
    };
    auto application = [&]() -> UiTask<void>
    {
        UiActionScope scope(ui, root);
        scope.hover(action);
        const auto restart = [&]() -> UiTask<void>
        {
            co_await ui.nextAnimationTick();
            // 在取消送達前，離開並重新進入同一筆註冊。
            scope.hover({ });
            action.delay = 0ms;
            scope.hover(action);
            co_await invoked.wait();
        };
        co_await boost::cobalt::left_race(restart(), scope.runHover());
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(calls == 1);
}

TEST_CASE("Framework hover delay discards removed and rebound registrations", "[ui][coroutine][actions]")
{
    TestPointer pointer;
    pointer.move(20, 20);
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView root(memory, "hover replacement");
    auto* group = root.addChild<Widget>();
    auto* target = group->addChild<UiRegion>(UiRect{ 0, 0, 50, 50 });
    int staleCalls{ }, calls{ };
    bool remove{ };
    SECTION("remove the target's ancestor") { remove = true; }
    SECTION("rebind the same widget") { }
    target->onHover([&]
        {
            ++staleCalls;
        },
        { .delay = 1h });
    memory.onPresent = [&]
    {
        if (memory.frames != 2)
        {
            return;
        }
        if (remove)
        {
            root.removeChild(*group);
            target = root.addChild<UiRegion>(UiRect{ 0, 0, 50, 50 });
        }
        target->onHover([&]
            {
                ++calls;
                return root.complete(3);
            });
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(root) == 3);
    };
    runUi(session, application(), waitForShutdown(ui));
    CHECK(staleCalls == 0);
    CHECK(calls == 1);
}
