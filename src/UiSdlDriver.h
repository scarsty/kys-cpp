#ifndef KYS_SRC_UI_SDL_DRIVER_H
#define KYS_SRC_UI_SDL_DRIVER_H

#include "UiActivationGate.h"
#include "UiSession.h"

// SDL input, presentation, and device state; owned by Application across the session lifetime.
class UiSdlDriver
{
public:
    UiSdlDriver() = default;
    UiSdlDriver(const UiSdlDriver&) = delete;
    UiSdlDriver& operator=(const UiSdlDriver&) = delete;

    UiSession::Driver driver();
    void enqueueEvent(UiSession& session, const SDL_Event& event);
    void setRenderStats(bool enabled);

private:
    UiActivationGate activationGate_;
    bool renderStats_ = false;

    void present();
    void pollInput(UiSession& session, Widget* view, bool interactive, std::uint64_t cutoff);
    bool handleGlobalEvent(UiSession& session, SDL_Event event);
};

#endif // KYS_SRC_UI_SDL_DRIVER_H
