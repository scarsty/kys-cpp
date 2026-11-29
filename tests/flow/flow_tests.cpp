#include "CifaWorkflow.h"
#include "UiLoop.h"
#include "UiActions.h"
#include "UiSdlInput.h"
#include "UiLayers.h"
#include <memory>
#include <boost/cobalt/race.hpp>
#include <stdexcept>

namespace
{
UiTask<void> waitForShutdown(UiInput<bool>& stop, bool& completed)
{
    co_await boost::cobalt::left_race(stop.wait(), UiLoop::current().delay(std::chrono::hours(1)));
    completed = true;
}

void testShutdown(bool beforeFirstFrame)
{
    UiLoop loop;
    UiInput<bool> stop;
    bool completed = false;
    loop.start(waitForShutdown(stop, completed));
    if (!beforeFirstFrame) loop.iterate();
    boost::asio::post(loop.executor(), [&] { stop.offer(true); });
    loop.finish();
    if (!completed || loop.iterate()) throw std::runtime_error("shutdown failed to retire the active timer");
}

void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

void testScreenActions()
{
    UiLoop loop;
    UiActionScope scope, nested;
    std::uint64_t generation = 1;
    int steps = 0;
    bool released = false;
    loop.start(scope.run(boost::cobalt::noop{}, generation));
    require(loop.poll() && scope.ready(), "screen did not become interactive");

    UiActions stale;
    stale.add([&]() -> UiTask<void> { ++steps; co_return; });
    scope.dispatch(std::move(stale), generation++);
    require(loop.poll() && !steps && scope.ready(), "stale input reached a new owner");

    UiActions actions;
    actions.add([&]() -> UiTask<void> {
        ++steps;
        ++generation;
        co_await nested.run(boost::cobalt::noop{}, generation);
        ++generation;
        ++steps;
    });
    actions.add([&]() -> UiTask<void> { ++steps; co_return; });
    scope.dispatch(std::move(actions), generation);
    require(steps == 0 && !scope.ready(), "action ran during input traversal");
    require(loop.poll() && steps == 1 && nested.ready(), "nested screen did not take focus");
    nested.close();
    require(loop.poll() && scope.ready() && steps == 3, "parent did not consume the child's result");

    auto lifetime = std::make_shared<int>(4);
    std::weak_ptr<int> observer = lifetime;
    UiActions suspended;
    suspended.add([&, lifetime]() -> UiTask<void> {
        UiScopeExit unwind([&] { released = !observer.expired(); });
        UiActionScope dialog;
        co_await dialog.run(boost::cobalt::noop{}, generation);
        steps = 99;
    });
    suspended.add([&]() -> UiTask<void> { steps = 100; co_return; });
    lifetime.reset();
    scope.dispatch(std::move(suspended), generation);
    require(loop.poll() && !scope.ready(), "suspended action accepted a second input");
    scope.close();
    require(!loop.poll() && released && observer.expired() && steps == 3,
        "screen teardown did not join its dialog and release captures in order");
}

void testModalFocus()
{
    enum class Screen { Title, Load, Close, Overlay };
    UiLayers<Screen> stack;
    UiInputFocus focus;
    Screen title = Screen::Title, load = Screen::Load, close = Screen::Close, overlay = Screen::Overlay;
    Uint64 now = 10;
    auto enter = [&](Screen& screen, UiPriority priority) {
        require(stack.mount(screen, UiLayer::Screen, priority), "modal failed to take focus");
        focus.transition(++now);
    };
    auto leave = [&](Screen& screen) {
        require(stack.unmount(screen), "dismissing the modal did not restore focus");
        focus.transition(++now);
    };
    auto key = [&](SDL_EventType type, SDL_Scancode code, bool repeat = false) {
        SDL_Event event{};
        event.key.type = type;
        event.key.timestamp = ++now;
        event.key.scancode = code;
        event.key.repeat = repeat;
        return focus.accepts(UiSdlInput(event));
    };
    enter(title, UiPriority::Content);
    enter(load, UiPriority::Content);
    require(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN), "load key was lost");
    enter(close, UiPriority::System);
    require(!stack.mount(overlay, UiLayer::Decoration, UiPriority::Content) && stack.owner() == &close,
        "overlay captured the system dialog's input");
    require(!focus.held(EVENT_KEY_DOWN, SDL_SCANCODE_RETURN) &&
        !key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, true) && !key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN),
        "held activation reached the close dialog");
    require(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_ESCAPE) && key(SDL_EVENT_KEY_UP, SDL_SCANCODE_ESCAPE),
        "fresh dismissal was lost");
    leave(close);
    require(stack.owner() == &load && !key(SDL_EVENT_KEY_UP, SDL_SCANCODE_ESCAPE),
        "one dismissal also closed Load");
    require(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_ESCAPE) && key(SDL_EVENT_KEY_UP, SDL_SCANCODE_ESCAPE),
        "restored Load could not be cancelled");
    leave(load);
    require(stack.owner() == &title && !stack.unmount(overlay), "title did not regain focus");

    SDL_Event pointer{};
    pointer.button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    pointer.button.button = SDL_BUTTON_LEFT;
    pointer.button.timestamp = now - 1;
    require(!focus.accepts(UiSdlInput(pointer)), "stale queued pointer reached Title");
    pointer.button.type = SDL_EVENT_MOUSE_BUTTON_UP;
    pointer.button.timestamp = ++now;
    require(!focus.accepts(UiSdlInput(pointer)), "release of stale press reached Title");
    focus.setFocused(false);
    focus.transition(++now);
    require(!key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN), "unfocused window accepted keyboard input");
    focus.setFocused(true);
    focus.transition(++now);
    require(!key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN), "blurred press activated the resumed window");

    SDL_Event axis{};
    axis.gaxis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    axis.gaxis.which = 2;
    axis.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTX;
    auto sample = [&](Sint16 value) {
        axis.gaxis.value = value;
        axis.gaxis.timestamp = ++now;
        focus.accepts(UiSdlInput(axis));
        return focus.axis(axis.gaxis.which, axis.gaxis.axis);
    };
    require(sample(18000) == 18000, "gamepad axis was lost");
    focus.transition(++now);
    require(sample(20000) == 0 && sample(0) == 0 && sample(18000) == 18000,
        "held gamepad axis crossed a modal or failed to rearm at neutral");
    axis.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    require(sample(3000) == 0, "partially held trigger activated a menu inside the dead zone");
    focus.transition(++now);
    require(focus.axis(axis.gaxis.which, axis.gaxis.axis) == 0, "partial trigger leaked into the new screen");
    SDL_Event finger{};
    finger.tfinger.type = SDL_EVENT_FINGER_DOWN;
    finger.tfinger.touchID = 2;
    finger.tfinger.fingerID = 4;
    finger.tfinger.timestamp = ++now;
    focus.accepts(UiSdlInput(finger));
    require(focus.contacts().contains({2, 4}), "touch did not reach the current virtual stick");
    finger.tfinger.type = SDL_EVENT_FINGER_MOTION;
    finger.tfinger.x = 0.75f;
    focus.accepts(UiSdlInput(finger));
    require(focus.contacts().at({2, 4}).x == 0.75f, "queued contact position did not update");
    finger.tfinger.type = SDL_EVENT_FINGER_CANCELED;
    focus.accepts(UiSdlInput(finger));
    require(focus.contacts().empty(), "cancelled contact persisted into virtual-stick sampling");
    finger.tfinger.type = SDL_EVENT_FINGER_DOWN;
    focus.accepts(UiSdlInput(finger));
    focus.transition(++now);
    finger.tfinger.type = SDL_EVENT_FINGER_MOTION;
    finger.tfinger.timestamp = ++now;
    focus.accepts(UiSdlInput(finger));
    require(focus.contacts().empty(), "held touch motion activated the next screen's virtual stick");
}

void testSceneWork()
{
    UiLoop loop;
    UiActionScope screen;
    UiInput<bool> suspended;
    std::uint64_t generation = 1;
    bool acted = false, joined = false;
    auto scene = [&]() -> UiTask<void> {
        UiScopeExit release([&] { joined = true; });
        co_await suspended.wait();
    };
    loop.start(screen.run(boost::cobalt::noop{}, generation, scene()));
    require(loop.poll() && suspended.waiting() && screen.ready(), "scene work occupied the input action");
    UiActions input;
    input.add([&]() -> UiTask<void> { acted = true; co_return; });
    screen.dispatch(std::move(input), generation);
    require(loop.poll() && acted && suspended.waiting(), "input displaced the scene task");
    screen.close();
    require(!loop.poll() && joined && !suspended.waiting(), "closing the scene did not join its work");
}

void testFrameSignals()
{
    UiLoop loop;
    int draws = 0, ticks = 0;
    auto display = [&]() -> UiTask<void> {
        while (draws < 4) { co_await loop.nextDisplayFrame(); ++draws; }
    };
    auto update = [&]() -> UiTask<void> {
        for (;;) { co_await loop.nextAnimationTick(); ++ticks; }
    };
    auto run = [&]() -> UiTask<void> { co_await boost::cobalt::left_race(display(), update()); };
    loop.start(run());
    require(loop.poll() && draws == 0 && ticks == 0, "poll advanced the game clock");
    auto now = std::chrono::steady_clock::now();
    require(loop.iterate(now) && loop.iterate(now) && loop.iterate(now), "display stopped early");
    require(draws == 3 && ticks == 1, "extra display requests advanced simulation");
    require(!loop.iterate(now + UiLoop::AnimationInterval), "unfinished display task");
    require(draws == 4 && ticks == 2 && ticks == loop.animationFrame(),
        "display and animation observers received the wrong clock");
}

struct Fixture
{
    UiLoop loop;
    cifa::Cifa script;
    UiInput<bool> cancel;
    int visits{}, result{};
    bool unwound{};

    Fixture()
    {
        script.register_function("frame", [this](cifa::ObjectVector&) -> cifa::Object
        {
            return cifa::Object(CifaWorkflow::wait(frameNumber()));
        });
        script.register_function("pause", [this](cifa::ObjectVector&) -> cifa::Object
        {
            CifaWorkflow::wait(frame());
            return {};
        });
        script.register_function("nested", [this](cifa::ObjectVector&) -> cifa::Object
        {
            CifaWorkflow::wait(CifaWorkflow::run(script, "record(frame());"));
            return cifa::Object(result);
        });
        script.register_function("record", [this](cifa::ObjectVector& args) -> cifa::Object
        {
            result = int(args.at(0));
            return {};
        });
    }

    UiTask<void> frame()
    {
        ++visits;
        UiScopeExit cleanup([this] { unwound = true; });
        co_await loop.nextDisplayFrame();
    }

    UiTask<int> frameNumber()
    {
        co_await frame();
        co_return visits;
    }

    UiTask<void> scenario()
    {
        co_await CifaWorkflow::run(script, "record(frame() + nested());");
        if (script.has_error() || script.has_runtime_error() || visits != 2 || result != 3)
            throw std::runtime_error("nested script did not resume with its host results");

        unwound = false;
        co_await boost::cobalt::left_race(cancel.wait(), CifaWorkflow::run(script,
            R"(run_string("pause(); record(98);"); record(99);)"));
        if (!unwound || result != 3 || visits != 3)
            throw std::runtime_error("cancelled script continued or leaked its suspended frame");
        co_await CifaWorkflow::run(script, "record(frame());");
        if (result != 4) throw std::runtime_error("interpreter did not recover after cancellation");
    }
};
}

int main()
{
    testScreenActions();
    testModalFocus();
    testSceneWork();
    testFrameSignals();
    testShutdown(true);
    testShutdown(false);
    Fixture test;
    test.loop.start(test.scenario());
    for (int frame = 0; frame < 20; ++frame)
    {
        if (test.visits == 3) test.cancel.offer(true);
        if (!test.loop.iterate()) return 0;
    }
    throw std::runtime_error("workflow stalled");
}
