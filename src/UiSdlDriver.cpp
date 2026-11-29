#include "UiSdlDriver.h"
#include "Audio.h"
#include "Font.h"
#include "McpServer.h"
#include "Engine.h"
#include "UiSession.h"
#include "VirtualStick.h"

void UiSdlDriver::enqueue(const SDL_Event& event)
{
    std::lock_guard lock(mutex_);
    pending_.emplace_back(event);
}

bool UiSdlDriver::dispatchOne(UiSession& session)
{
    std::optional<UiSdlInput> event;
    {
        std::lock_guard lock(mutex_);
        if (pending_.empty()) return false;
        event.emplace(std::move(pending_.front()));
        pending_.pop_front();
    }
    const bool accepted = focus_.accepts(*event);
    switch (event->type)
    {
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
    {
        if (event->contact.first == SDL_MOUSE_TOUCHID || event->contact.first == SDL_PEN_TOUCHID) return true;
        const bool claimed = session.stick_ && session.stick_->handleContact(*event, accepted);
        int width, height;
        Engine::getInstance()->getWindowSize(width, height);
        const bool mouseEnabled = SDL_GetHintBoolean(SDL_HINT_TOUCH_MOUSE_EVENTS, true);
        if (auto pointer = focus_.touchPointer(*event, accepted, claimed || !mouseEnabled, width, height))
            session.offer(std::move(*pointer));
        return true;
    }
    }
    if (!handleGlobal(session, event->type) && accepted)
        session.offer(std::move(event->input));
    return true;
}

bool UiSdlDriver::handleGlobal(UiSession& session, Uint32 type)
{
    switch (type)
    {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        session.requestClose();
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        Engine::getInstance()->resizeRenderTexturesToWindow();
        session.windowResized();
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        Engine::getInstance()->checkGameControllers();
        break;
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        Audio::getInstance()->pauseMusic();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focus_.setFocused(false);
        session.flushInput();
        break;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        Audio::getInstance()->resumeMusic();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focus_.setFocused(true);
        session.flushInput();
        break;
    default:
        return false;
    }
    return true;
}

void UiSdlDriver::present()
{
    auto t = Engine::getTicks() - lastPresent_;
    auto e = Engine::getInstance();
    if (renderMessage_)
    {
        int w = e->getPresentWidth();
        int h = e->getPresentHeight();
        Font::getInstance()->draw(std::format("Render one frame in {:.3f} ms", t), 20, w - 300, h - 60);
        Font::getInstance()->draw(std::format("Render texture time is {}", Engine::getInstance()->getRenderTimes()), 20, w - 300, h - 35);
        e->resetRenderTimes();
    }
    e->resetRenderTarget();
    e->fillColor({ 0, 0, 0, 255 }, 0, 0, -1, -1, BLENDMODE_NONE);
    e->renderMainTextureToWindow();
    Font::getInstance()->executeDrawCalls();
    McpServer::instance().captureFrame();
    e->renderPresent();
    e->setRenderMainTexture();
    lastPresent_ = Engine::getTicks();
}
