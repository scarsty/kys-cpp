#include "UiFlow.h"
#include "Widget.h"
#include "Engine.h"
#include "Audio.h"
#include "GameUtil.h"
#include "Menu.h"

UiSession::UiSession() : UiSession(Driver{
                                       .present = []
                                       {
                                           Widget::present();
                                       },
                                       .pumpEvents = []
                                       {
                                           PointerInput::instance().pumpSdlEvents();
                                       },
                                       .resetPrimaryPointer = []
                                       {
                                       },
                                       .toggleFullscreen = []
                                       {
                                           Engine::getInstance()->toggleFullscreen();
                                       },
                                       .drawScrim = []
                                       {
                                           Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
                                       },
                                       .modalDismissed = []
                                       {
                                           GameUtil::lastDialogDismissTime() = Engine::getTicks();
                                       },
                                       .dispatchInput = [this](Widget* view, bool interactive, std::uint64_t cutoff)
                                       {
                                           return pollInput(view, interactive, cutoff);
                                       },
                                       .inputPending = []
                                       {
                                           return !PointerInput::instance().empty();
                                       },
                                       .inputTime = []
                                       {
                                           return SDL_GetTicksNS();
                                       },
                                       .acquireInput = [this]
                                       {
                                           activationGate_.acquire();
                                       },
                                       .activationsReleased = [this]
                                       {
                                           return activationGate_.released();
                                       },
                                       .textInput = [](std::optional<SDL_Rect> area)
                                       {
                                           auto* engine = Engine::getInstance();
                                           engine->stopTextInput();
                                           if (area)
                                           {
                                               engine->setTextInputArea(area->x, area->y, area->w, area->h);
                                               engine->startTextInput();
                                           }
                                       },
                                   },
                                   std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double, std::milli>(Widget::getRefreshInterval())))
{
}

bool UiSession::handleGlobalEvent(EngineEvent event)
{
    if (Engine::isFullscreenHotkey(event))
    {
        if (event.type == EVENT_KEY_DOWN && !event.key.repeat)
        {
            toggleFullscreen();
        }
        return true;
    }
    switch (event.type)
    {
    case EVENT_WINDOW_RESIZED:
        Engine::getInstance()->commitPresentPosition(Engine::getInstance()->getMainTexture(), event);
        [[fallthrough]];
    case EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case EVENT_WINDOW_MAXIMIZED:
    case EVENT_WINDOW_RESTORED:
        inputTransition();
        return true;
    case EVENT_WINDOW_HIDDEN:
    case EVENT_WINDOW_FOCUS_LOST:
    case EVENT_WINDOW_FOCUS_GAINED:
    case EVENT_WILL_ENTER_BACKGROUND:
    case EVENT_DID_ENTER_BACKGROUND:
    case EVENT_WILL_ENTER_FOREGROUND:
    case EVENT_DID_ENTER_FOREGROUND:
        activationGate_.reset();
        windowInteractive_ = event.type == EVENT_WINDOW_FOCUS_GAINED || event.type == EVENT_DID_ENTER_FOREGROUND;
        inputTransition();
        Widget::resetPointerInputForSystemTransition();
        if (event.type == EVENT_DID_ENTER_BACKGROUND)
        {
            Audio::getInstance()->pauseMusic();
        }
        if (event.type == EVENT_DID_ENTER_FOREGROUND)
        {
            Audio::getInstance()->resumeMusic();
        }
        return true;
    case EVENT_GAMEPAD_REMOVED:
        activationGate_.removeGamepad(event.gdevice.which);
        [[fallthrough]];
    case EVENT_GAMEPAD_ADDED:
        Engine::getInstance()->checkGameControllers();
        return true;
    case EVENT_QUIT:
    case EVENT_WINDOW_CLOSE_REQUESTED:
        requestClose();
        return true;
    default:
        return false;
    }
}

void UiSession::run(UiTask<void> application)
{
    run(std::move(application), serveSystemRequests());
}

UiTask<void> UiSession::serveSystemRequests()
{
    UiFlow system(*this, UiPriority::System);
    for (;;)
    {
        const auto request = co_await uiAwaitOutput(systemRequests_);
        const int choice = co_await showSystemExit(system, !request.game.expired());
        if (choice == 1)
        {
            requestShutdown();
        }
        else if (choice == 2)
        {
            if (auto scope = request.game.lock())
            {
                scope->returnToTitle = true;
                scope->cancellation.emit(asio::cancellation_type::all);
            }
        }
    }
}

UiTask<int> UiSession::showSystemExit(UiFlow& ui, bool inGame)
{
    MenuText menu;
    menu.setStrings({ "我點錯了", "離開遊戲", "返回開頭" });
    menu.setFontSize(24);
    menu.setIsDark(1);
    menu.arrange(0, 0, 0, 40);
    menu.setPosition(Engine::getInstance()->getUIWidth() - 150, 20);
    if (!inGame)
    {
        menu.getChild(2)->setVisible(false);
    }
    const int choice = co_await menu.run(ui);
    co_return choice;
}

std::optional<QueuedSdlEvent> UiSession::pollInput(
    Widget* view, bool interactive, std::uint64_t cutoff)
{
    auto& input = PointerInput::instance();
    if (input.empty())
    {
        return { };
    }
    auto queued = input.popPending();
    auto event = queued.event();
    const bool eligible = activationGate_.observe(event, interactive && event.common.timestamp >= cutoff);
    if (handleGlobalEvent(event))
    {
        return { };
    }
    if (isResidualSyntheticPointerEvent(event))
    {
        return { };
    }

    if (event.type == EVENT_FINGER_DOWN || event.type == EVENT_FINGER_MOTION
        || event.type == EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED)
    {
        auto finger = input.processFingerEvent(event);
        if (!eligible)
        {
            input.rejectActiveTouchContacts();
            return { };
        }
        if (finger)
        {
            if (view->touchPolicy() == TouchPolicy::DirectTouch)
            {
                view->onTouchSample(finger->sample);
            }
            else if (finger->primaryGameEligible)
            {
                view->dispatchPointerEvent(input.makeTouchPointerEvent(finger->sample));
            }
        }
        return queued;
    }
    if (event.type == EVENT_MOUSE_MOTION || event.type == EVENT_MOUSE_BUTTON_DOWN
        || event.type == EVENT_MOUSE_BUTTON_UP || event.type == EVENT_MOUSE_WHEEL)
    {
        const auto pointer = input.makeMousePointerEvent(event);
        if (eligible)
        {
            view->dispatchPointerEvent(pointer);
        }
    }
    else if (eligible && (event.type == EVENT_TEXT_INPUT || event.type == EVENT_TEXT_EDITING))
    {
        view->dispatchTextEvent(event);
    }
    else if (eligible)
    {
        view->dispatchInput(event);
    }
    return queued;
}
