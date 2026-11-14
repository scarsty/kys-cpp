#pragma once

#include "UiActivationGate.h"
#include "UiSession.h"

// SDL 輸入、呈現與裝置狀態；由 Application 持有，生命週期涵蓋工作階段。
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
