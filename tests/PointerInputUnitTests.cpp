#include "BattleSceneCamera.h"
#include "PointerInput.h"
#include "UiControls.h"
#include "UiRegion.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <string>
#include <type_traits>

using Catch::Approx;

static_assert(!std::is_convertible_v<WindowPoint, UiPoint>);
static_assert(!std::is_convertible_v<SDL_FPoint, UiPoint>);
static_assert(!std::is_convertible_v<UiRect, SDL_Rect>);

TEST_CASE("UI and window geometry convert at the input boundary including text-input areas", "[pointer_input]")
{
    const PresentGeometrySnapshot geometry{ .windowWidth = 1920, .windowHeight = 1080, .presentRect = { 160, 90, 1600, 900 }, .uiWidth = 1280, .uiHeight = 720 };
    CHECK(geometry.toUiPosition({ 160, 90 }) == UiPoint{ 0, 0 });
    CHECK(geometry.toUiPosition({ 960, 540 }) == UiPoint{ 640, 360 });
    CHECK(geometry.toUiDelta({ 40, 50 }) == UiPoint{ 32, 40 });
    const auto area = geometry.toWindowRect({ 640, 360, 240, 24 });
    CHECK(area.x == 960);
    CHECK(area.y == 540);
    CHECK(area.w == 300);
    CHECK(area.h == 30);
    CHECK_FALSE(geometry.insidePresent({ 159, 540 }));
    CHECK(geometry.insidePresent({ 160, 90 }));
    CHECK_FALSE(geometry.insidePresent({ 1760, 990 }));
}

namespace
{
class PointerRouteProbe : public Widget
{
public:
    std::function<PointerResult(const PointerEvent&)> handle = [](const auto&)
    {
        return PointerResult::Ignored;
    };
    int calls{ };

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        ++calls;
        return handle(event);
    }
};
}

TEST_CASE("PointerInput maps normalized touch coordinates through the committed present geometry", "[pointer_input]")
{
    PresentGeometrySnapshot geometry;
    geometry.revision = 7;
    geometry.windowWidth = 1920;
    geometry.windowHeight = 1080;
    geometry.presentRect = {160, 0, 1600, 900};
    geometry.uiWidth = 1280;
    geometry.uiHeight = 720;

    const auto first = makeTouchSample(
        TouchPhase::Down,
        {1, 2},
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        1.0f,
        9,
        11,
        geometry);
    const auto last = makeTouchSample(
        TouchPhase::Motion,
        {1, 2},
        1.0f,
        1.0f,
        0.25f,
        -0.5f,
        1.0f,
        9,
        12,
        geometry);

    CHECK(first.windowPosition.x == 0.0f);
    CHECK(first.windowPosition.y == 0.0f);
    CHECK_FALSE(first.insidePresent);
    CHECK(last.windowPosition.x == 1919.0f);
    CHECK(last.windowPosition.y == 1079.0f);
    CHECK(last.windowDelta.x == 479.75f);
    CHECK(last.windowDelta.y == -539.5f);
    CHECK(last.uiPosition.x == Approx(1407.2f));
    CHECK(last.uiPosition.y == Approx(863.2f));
}

TEST_CASE("PrimaryPointerTracker never promotes a secondary finger during one physical sequence", "[pointer_input]")
{
    PrimaryPointerTracker tracker;
    const TouchFingerKey first{1, 10};
    const TouchFingerKey second{1, 11};

    CHECK(tracker.onDown(first));
    CHECK_FALSE(tracker.onDown(second));
    CHECK(tracker.isPrimary(first));
    CHECK_FALSE(tracker.isPrimary(second));

    tracker.onTerminal(first);
    CHECK_FALSE(tracker.hasPrimary());
    CHECK_FALSE(tracker.isPrimary(second));

    tracker.onTerminal(second);
    const TouchFingerKey next{1, 12};
    CHECK(tracker.onDown(next));
    CHECK(tracker.isPrimary(next));
}

TEST_CASE("PointerInput rejects residual synthesized touch and pen streams", "[pointer_input]")
{
    SDL_Event mouse = {};
    mouse.type = SDL_EVENT_MOUSE_MOTION;
    mouse.motion.which = SDL_TOUCH_MOUSEID;
    CHECK(isResidualSyntheticPointerEvent(mouse));

    SDL_Event touch = {};
    touch.type = SDL_EVENT_FINGER_DOWN;
    touch.tfinger.touchID = SDL_MOUSE_TOUCHID;
    CHECK(isResidualSyntheticPointerEvent(touch));

    touch.tfinger.touchID = SDL_PEN_TOUCHID;
    CHECK(isResidualSyntheticPointerEvent(touch));

    touch.tfinger.touchID = 42;
    CHECK_FALSE(isResidualSyntheticPointerEvent(touch));
}

TEST_CASE("computePresentLayout uses one stable formula for rendering and pointer conversion", "[pointer_input]")
{
    PresentLayoutInput input;
    input.windowWidth = 1920;
    input.windowHeight = 1080;
    input.textureWidth = 1280;
    input.textureHeight = 720;
    input.uiWidth = 1280;
    input.uiHeight = 720;

    const auto geometry = computePresentLayout(input, 3);
    CHECK(geometry.revision == 3);
    CHECK(geometry.presentRect.x == 0);
    CHECK(geometry.presentRect.y == 0);
    CHECK(geometry.presentRect.w == 1920);
    CHECK(geometry.presentRect.h == 1080);

    input.windowWidth = 2000;
    const auto letterboxed = computePresentLayout(input, 4);
    CHECK(letterboxed.presentRect.x == 40);
    CHECK(letterboxed.presentRect.y == 0);
    CHECK(letterboxed.presentRect.w == 1920);
    CHECK(letterboxed.presentRect.h == 1080);
}

TEST_CASE("PointerInput preserves pointer and legacy queue order", "[pointer_input]")
{
    PointerInput input;
    SDL_Event down = {};
    down.type = SDL_EVENT_FINGER_DOWN;
    SDL_Event key = {};
    key.type = SDL_EVENT_KEY_UP;
    SDL_Event up = {};
    up.type = SDL_EVENT_FINGER_UP;

    input.enqueue(QueuedSdlEvent(down));
    input.enqueue(QueuedSdlEvent(key));
    input.enqueue(QueuedSdlEvent(up));

    REQUIRE(input.pendingCount() == 3);
    CHECK(input.frontIsPointer());
    CHECK(input.popPending().event().type == SDL_EVENT_FINGER_DOWN);
    CHECK_FALSE(input.frontIsPointer());
    CHECK(input.popPending().event().type == SDL_EVENT_KEY_UP);
    CHECK(input.frontIsPointer());
    CHECK(input.popPending().event().type == SDL_EVENT_FINGER_UP);
}

TEST_CASE("PointerInput owns SDL temporary event payloads", "[pointer_input][event_lifetime]")
{
    SECTION("text input and editing")
    {
        PointerInput input;
        char inputText[] = "showmethemoney";
        SDL_Event textInput = {};
        textInput.type = SDL_EVENT_TEXT_INPUT;
        textInput.text.text = inputText;
        input.enqueue(QueuedSdlEvent(textInput));

        char editingText[] = "候選";
        SDL_Event textEditing = {};
        textEditing.type = SDL_EVENT_TEXT_EDITING;
        textEditing.edit.text = editingText;
        input.enqueue(QueuedSdlEvent(textEditing));

        inputText[0] = 'X';
        editingText[0] = 'X';

        const auto queuedInput = input.popPending();
        CHECK(std::string(queuedInput.event().text.text) == "showmethemoney");
        const auto queuedEditing = input.popPending();
        CHECK(std::string(queuedEditing.event().edit.text) == "候選");
    }

    SECTION("IME candidates")
    {
        PointerInput input;
        char first[] = "第一";
        char second[] = "第二";
        const char* candidates[] = {first, second};
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_EDITING_CANDIDATES;
        event.edit_candidates.candidates = candidates;
        event.edit_candidates.num_candidates = 2;
        input.enqueue(QueuedSdlEvent(event));

        first[0] = 'X';
        second[0] = 'X';

        const auto queued = input.popPending();
        REQUIRE(queued.event().edit_candidates.candidates != nullptr);
        CHECK(std::string(queued.event().edit_candidates.candidates[0]) == "第一");
        CHECK(std::string(queued.event().edit_candidates.candidates[1]) == "第二");
    }

    SECTION("drop and clipboard data")
    {
        PointerInput input;
        char source[] = "Explorer";
        char path[] = "save.dat";
        SDL_Event drop = {};
        drop.type = SDL_EVENT_DROP_FILE;
        drop.drop.source = source;
        drop.drop.data = path;
        input.enqueue(QueuedSdlEvent(drop));

        char firstMime[] = "text/plain";
        char secondMime[] = "text/html";
        const char* mimeTypes[] = {firstMime, secondMime};
        SDL_Event clipboard = {};
        clipboard.type = SDL_EVENT_CLIPBOARD_UPDATE;
        clipboard.clipboard.mime_types = mimeTypes;
        clipboard.clipboard.num_mime_types = 2;
        input.enqueue(QueuedSdlEvent(clipboard));

        source[0] = 'X';
        path[0] = 'X';
        firstMime[0] = 'X';
        secondMime[0] = 'X';

        const auto queuedDrop = input.popPending();
        CHECK(std::string(queuedDrop.event().drop.source) == "Explorer");
        CHECK(std::string(queuedDrop.event().drop.data) == "save.dat");
        const auto queuedClipboard = input.popPending();
        REQUIRE(queuedClipboard.event().clipboard.mime_types != nullptr);
        CHECK(std::string(queuedClipboard.event().clipboard.mime_types[0]) == "text/plain");
        CHECK(std::string(queuedClipboard.event().clipboard.mime_types[1]) == "text/html");
    }
}

TEST_CASE("PointerInput converts native mouse events without querying device state", "[pointer_input]")
{
    PointerInput input;
    PresentGeometrySnapshot geometry;
    geometry.revision = 1;
    geometry.windowWidth = 1920;
    geometry.windowHeight = 1080;
    geometry.presentRect = {160, 0, 1600, 900};
    geometry.uiWidth = 1280;
    geometry.uiHeight = 720;
    input.commitPresentGeometry(geometry);

    SDL_Event down = {};
    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    down.button.which = 4;
    down.button.button = SDL_BUTTON_LEFT;
    down.button.down = true;
    down.button.x = 960.0f;
    down.button.y = 450.0f;
    down.button.windowID = 8;
    down.button.timestamp = 10;
    down.button.clicks = 2;

    const auto pointer = input.makeMousePointerEvent(down);
    CHECK(pointer.phase == PointerPhase::ButtonDown);
    CHECK(pointer.source == PointerSource::Mouse);
    CHECK(pointer.pointerId == 4);
    CHECK(pointer.clicks == 2);
    CHECK(pointer.uiPosition.x == Approx(640.0f));
    CHECK(pointer.uiPosition.y == Approx(360.0f));
    CHECK(pointer.insidePresent);

    SDL_Event wheel = {};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.which = 4;
    wheel.wheel.x = -1.0f;
    wheel.wheel.y = 2.0f;
    wheel.wheel.mouse_x = 560.0f;
    wheel.wheel.mouse_y = 225.0f;
    const auto wheelPointer = input.makeMousePointerEvent(wheel);
    CHECK(wheelPointer.uiPosition.x == Approx(320.0f));
    CHECK(wheelPointer.uiPosition.y == Approx(180.0f));
}

TEST_CASE("PointerInput commits present geometry synchronously on the game thread", "[pointer_input]")
{
    PointerInput input;
    PresentGeometrySnapshot initial{1, 1280, 720, {0, 0, 1280, 720}, 1280, 720};
    input.commitPresentGeometry(initial);
    PresentGeometrySnapshot resized{2, 1920, 1080, {0, 0, 1920, 1080}, 1280, 720};
    input.commitPresentGeometry(resized);

    CHECK(input.presentGeometry().revision == 2);
    CHECK(input.empty());
}

TEST_CASE("Queued pointer keeps old geometry until its following resize is consumed", "[pointer_input][present_geometry]")
{
    PointerInput input;
    const PresentGeometrySnapshot layout0{1, 1280, 720, {0, 0, 1280, 720}, 1280, 720};
    input.commitPresentGeometry(layout0);

    SDL_Event unrelated = {};
    unrelated.type = SDL_EVENT_USER;
    input.enqueue(QueuedSdlEvent(unrelated));

    SDL_Event pointer = {};
    pointer.type = SDL_EVENT_MOUSE_MOTION;
    pointer.motion.x = 640.0f;
    pointer.motion.y = 360.0f;
    input.enqueue(QueuedSdlEvent(pointer));

    SDL_Event resize = {};
    resize.type = SDL_EVENT_WINDOW_RESIZED;
    resize.window.data1 = 1920;
    resize.window.data2 = 1080;
    input.enqueue(QueuedSdlEvent(resize));

    CHECK(input.popPending().event().type == SDL_EVENT_USER);
    const auto pointerEvent = input.popPending();
    const auto queuedPointer = input.makeMousePointerEvent(pointerEvent.event());
    CHECK(queuedPointer.uiPosition.x == Approx(640.0f));
    CHECK(queuedPointer.uiPosition.y == Approx(360.0f));

    PresentLayoutInput resizedLayout;
    resizedLayout.textureWidth = 1280;
    resizedLayout.textureHeight = 720;
    resizedLayout.uiWidth = 1280;
    resizedLayout.uiHeight = 720;
    const auto resizeEvent = input.popPending();
    REQUIRE(applyWindowResizeToPresentLayout(resizedLayout, resizeEvent.event()));
    input.commitPresentGeometry(computePresentLayout(resizedLayout, 2));

    CHECK(input.presentGeometry().revision == 2);
    CHECK(input.presentGeometry().windowWidth == 1920);
    CHECK(input.presentGeometry().windowHeight == 1080);
}

TEST_CASE("PointerInput hard reset abandons a lost primary contact and accepts a new one", "[pointer_input]")
{
    PointerInput input;
    input.commitPresentGeometry({1, 1280, 720, {0, 0, 1280, 720}, 1280, 720});
    SDL_Event down = {};
    down.type = SDL_EVENT_FINGER_DOWN;
    down.tfinger.touchID = SDL_TouchID{1};
    down.tfinger.fingerID = SDL_FingerID{7};
    down.tfinger.x = 0.5f;
    down.tfinger.y = 0.5f;
    const auto first = input.processFingerEvent(down);
    REQUIRE(first.has_value());
    CHECK(first->primary);

    input.resetTouchState();
    SDL_Event motion = down;
    motion.type = SDL_EVENT_FINGER_MOTION;
    CHECK_FALSE(input.processFingerEvent(motion).has_value());

    SDL_Event nextDown = down;
    nextDown.tfinger.fingerID = SDL_FingerID{8};
    const auto next = input.processFingerEvent(nextDown);
    REQUIRE(next.has_value());
    CHECK(next->primary);

    SDL_Event lateUp = down;
    lateUp.type = SDL_EVENT_FINGER_UP;
    CHECK_FALSE(input.processFingerEvent(lateUp).has_value());

    SDL_Event nextUp = nextDown;
    nextUp.type = SDL_EVENT_FINGER_UP;
    const auto terminal = input.processFingerEvent(nextUp);
    REQUIRE(terminal.has_value());
    CHECK(terminal->primary);
    CHECK(terminal->physicalSequenceEnded);
}

TEST_CASE("Pointer route offers an ignored wheel to its ancestor exactly once", "[pointer_routing]")
{
    PointerRouteProbe outside;
    auto* root = outside.addChild<PointerRouteProbe>();
    auto* child = root->addChild<PointerRouteProbe>();
    root->setSize(100, 100);
    child->setSize(100, 100);
    root->handle = [](const auto&)
    {
        return Widget::PointerResult::Handled;
    };
    PointerEvent event{ };
    event.phase = PointerPhase::Wheel;
    event.uiPosition = { 10, 10 };
    root->dispatchPointerEvent(event);

    CHECK(child->calls == 1);
    CHECK(root->calls == 1);
    CHECK(outside.calls == 0);

    root->handle = child->handle;
    root->dispatchPointerEvent(event);
    CHECK(outside.calls == 0);
}

TEST_CASE("Disabled controls let ancestors scroll while blocking pointer activation", "[pointer_routing]")
{
    PointerRouteProbe root;
    root.setSize(100, 100);
    auto* child = root.addChild<PointerRouteProbe>();
    child->setSize(32, 30).setEnabled(false);
    root.handle = [](const auto&) { return Widget::PointerResult::Handled; };

    PointerEvent event{ .phase = PointerPhase::Wheel, .uiPosition = {10, 10} };
    root.dispatchPointerEvent(event);
    CHECK(root.calls == 1);
    CHECK(child->calls == 0);

    event.phase = PointerPhase::ButtonDown;
    event.button = SDL_BUTTON_LEFT;
    root.dispatchPointerEvent(event);
    event.phase = PointerPhase::ButtonUp;
    root.dispatchPointerEvent(event);
    CHECK(root.calls == 1);
    CHECK(child->calls == 0);
    CHECK(root.focusedChild() == nullptr);
}

TEST_CASE("A captured pointer stays with one child until release or cancellation", "[pointer_routing]")
{
    PointerRouteProbe root;
    auto* child = root.addChild<PointerRouteProbe>();
    root.setSize(100, 100);
    child->setSize(100, 100);
    root.handle = child->handle = [](const auto& event)
    {
        return event.phase == PointerPhase::ButtonDown ? Widget::PointerResult::Captured : Widget::PointerResult::Ignored;
    };
    PointerEvent event{ };
    event.phase = PointerPhase::ButtonDown;
    event.source = PointerSource::Mouse;
    event.button = SDL_BUTTON_LEFT;
    event.uiPosition = { 10, 10 };
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 1);
    CHECK(root.calls == 0);

    event.pointerId = 2;
    root.dispatchPointerEvent(event);
    event.phase = PointerPhase::ButtonUp;
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 1);

    event.pointerId = 0;
    event.phase = PointerPhase::Motion;
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 2);
    CHECK(root.calls == 0);
    event.phase = PointerPhase::ButtonUp;
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 3);
    CHECK(root.calls == 0);
    CHECK(child->getState() == Widget::NodePass);
    event.phase = PointerPhase::ButtonDown;
    root.dispatchPointerEvent(event);
    event.phase = PointerPhase::Cancel;
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 5);
    CHECK(root.calls == 0);
    CHECK(child->getState() == Widget::NodeNormal);
    event.phase = PointerPhase::ButtonUp;
    root.dispatchPointerEvent(event);
    CHECK(child->calls == 5);
}

TEST_CASE("Ignored child lets the 2D camera ancestor capture and drag", "[pointer_routing][battle_camera]")
{
    auto& input = PointerInput::instance();
    input.commitPresentGeometry({1, 1280, 720, {0, 0, 1280, 720}, 1280, 720});

    BattleSceneCamera camera;
    const BattleSceneCameraBounds bounds{6400.0f, 6400.0f, 320.0f, 240.0f};
    Pointf center{1000.0f, 1000.0f, 0.0f};
    PointerEvent event;
    event.source = PointerSource::Mouse;
    event.pointerId = 1;
    event.button = SDL_BUTTON_LEFT;
    event.insidePresent = true;
    event.phase = PointerPhase::ButtonDown;

    PointerRouteProbe root;
    auto* child = root.addChild<PointerRouteProbe>();
    root.setSize(100, 100);
    child->setSize(100, 100);
    event.uiPosition = { 10, 10 };
    root.handle = [&](const PointerEvent& inputEvent)
    {
        camera.handleManualInput(inputEvent, center, bounds, true);
        return camera.manualDragging() ? Widget::PointerResult::Captured : Widget::PointerResult::Ignored;
    };
    root.dispatchPointerEvent(event);

    CHECK(child->calls == 1);
    CHECK(root.calls == 1);
    CHECK(camera.manualDragging());

    event.phase = PointerPhase::Motion;
    event.uiDelta = {10.0f, 5.0f};
    const auto moved = camera.handleManualInput(event, center, bounds, true);
    REQUIRE(moved.has_value());
    CHECK(moved->x < center.x);
    CHECK(moved->y < center.y);

    event.phase = PointerPhase::ButtonUp;
    camera.handleManualInput(event, *moved, bounds, true);
    CHECK_FALSE(camera.manualDragging());
}

TEST_CASE("Focus groups share navigation and child pointer capture", "[pointer_routing][focus]")
{
    UiFocusGroup menu;
    menu.addChild<UiRegion>()->setFrame({ 0, 0, 100, 30 });
    auto second = menu.addChild<UiRegion>();
    second->setFrame({ 0, 40, 100, 30 });
    menu.focusChild(0);
    CHECK(menu.navigateFocus({ UiNavigation::Down }));
    CHECK(menu.focusedIndex() == 1);
    second->setEnabled(false);
    CHECK(menu.navigateFocus({ UiNavigation::Next }));
    CHECK(menu.focusedIndex() == 0);
    second->setEnabled(true);

    PointerEvent event;
    event.source = PointerSource::Touch;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    event.uiPosition = { 30, 50 };
    menu.dispatchPointerEvent(event);
    CHECK(menu.focusedIndex() == 1);
    CHECK(second->getState() == Widget::NodePress);
    CHECK(menu.getState() == Widget::NodeNormal);
    event.phase = PointerPhase::Cancel;
    menu.dispatchPointerEvent(event);
    CHECK(menu.focusedIndex() == 1);
    CHECK(second->getState() == Widget::NodeNormal);
}

TEST_CASE("Pointer capture is canceled when its target subtree is invalidated", "[pointer_input]")
{
    CHECK(pointerCaptureInvalidationNeeded(true, true));
    CHECK_FALSE(pointerCaptureInvalidationNeeded(true, false));
    CHECK_FALSE(pointerCaptureInvalidationNeeded(false, true));
    CHECK(pointerCaptureContactRejectionNeeded(PointerSource::Touch));
    CHECK_FALSE(pointerCaptureContactRejectionNeeded(PointerSource::Mouse));
}


TEST_CASE("Loading discards queued user actions but preserves window events", "[pointer_input][loading]")
{
    PointerInput input;
    for (const auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_KEY_UP,
        SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_GAMEPAD_BUTTON_UP,
        SDL_EVENT_MOUSE_WHEEL, SDL_EVENT_QUIT})
    {
        SDL_Event event{};
        event.type = type;
        input.enqueue(QueuedSdlEvent(event));
    }
    input.discardPendingUserInput();
    REQUIRE(input.pendingCount() == 2);
    CHECK(input.popPending().event().type == SDL_EVENT_WINDOW_RESIZED);
    CHECK(input.popPending().event().type == SDL_EVENT_QUIT);
}

TEST_CASE("A touch held during loading must end before a fresh gesture can activate", "[pointer_input][loading]")
{
    PointerInput input;
    input.commitPresentGeometry({1, 1280, 720, {0, 0, 1280, 720}, 1280, 720});
    SDL_Event event{};
    event.type = SDL_EVENT_FINGER_DOWN;
    event.tfinger.touchID = 1;
    event.tfinger.fingerID = 2;
    event.tfinger.x = 0.5f;
    event.tfinger.y = 0.5f;
    input.enqueue(QueuedSdlEvent(event));
    input.discardPendingUserInput();
    CHECK(input.empty());
    event.type = SDL_EVENT_FINGER_MOTION;
    CHECK_FALSE(input.processFingerEvent(event));
    event.type = SDL_EVENT_FINGER_UP;
    CHECK_FALSE(input.processFingerEvent(event));
    event.type = SDL_EVENT_FINGER_DOWN;
    const auto fresh = input.processFingerEvent(event);
    REQUIRE(fresh);
    CHECK(fresh->primaryGameEligible);
}
