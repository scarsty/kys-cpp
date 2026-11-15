#include "UiActivationGate.h"
#include "UiFocus.h"
#include "UiGestures.h"
#include "UiInput.h"
#include "UiNavigation.h"
#include "UiTask.h"
#include <boost/asio/io_context.hpp>
#include <boost/cobalt/promise.hpp>
#include <boost/system/system_error.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Navigation uses the same intent for keyboard and controller and skips disabled targets",
    "[ui][interactions]")
{
    SDL_Event key{ };
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = SDLK_LEFT;
    SDL_Event pad{ };
    pad.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    pad.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    CHECK(uiNavigation(key)->action == uiNavigation(pad)->action);
    key.key.key = SDLK_TAB;
    key.key.mod = SDL_KMOD_SHIFT;
    CHECK(uiNavigation(key)->action == UiNavigation::Previous);
    CHECK(nextUiFocus(0, 4, 1, [](int i)
              {
                  return i == 0 || i == 3;
              })
        == 3);
    CHECK(nextUiFocus(0, 4, -1, [](int i)
              {
                  return i == 0 || i == 3;
              })
        == 3);
    CHECK(nextUiFocus(-1, 0) == -1);
}

TEST_CASE("Portrait gestures preserve target identity and consume long press releases", "[ui][interactions]")
{
    UiPressGesture gesture;
    PointerEvent event;
    event.source = PointerSource::Touch;
    event.button = SDL_BUTTON_LEFT;
    event.phase = PointerPhase::ButtonDown;
    const UiPressTarget first{ "piece:1", "piece:1", false, true };
    const UiPressTarget replacement{ "piece:2", "piece:2", false, true };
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

TEST_CASE("Selection confirmation waits for another click on the same explicit selection", "[ui][interactions]")
{
    UiConfirmation confirmation;
    // 預設預覽不算點選；確認不依賴 SDL 連擊次數或兩次點選的時間間隔。
    CHECK(confirmation.armedKey.empty());
    CHECK_FALSE(confirmation.confirm("talent:0"));
    CHECK(confirmation.armedKey == "talent:0");
    CHECK(confirmation.confirm("talent:0"));
    CHECK(confirmation.armedKey.empty());

    // 換選、回到前一項與重新開啟畫面，都必須重新鎖定。
    CHECK_FALSE(confirmation.confirm("reward:0"));
    CHECK_FALSE(confirmation.confirm("reward:1"));
    CHECK_FALSE(confirmation.confirm("reward:0"));
    confirmation.reset();
    CHECK_FALSE(confirmation.confirm("reward:0"));
    CHECK(confirmation.confirm("reward:0"));
}

TEST_CASE("Controller navigation repeats and releases through the common input boundary", "[ui][interactions]")
{
    UiNavigationRepeat repeat;
    SDL_Event event{ };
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
    {
        CHECK_THROWS_AS(running.get(), boost::system::system_error);
    }
}
