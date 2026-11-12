#pragma once
#include "UiSession.h"
#include <string>

class Application
{
public:
    void start();

    bool iterate() { return session_.iterate(); }

    void enqueueEvent(const SDL_Event& event) { session_.enqueueEvent(event); }

    void config();

    std::string renderer_, title_;

private:
    UiSession session_;
};
