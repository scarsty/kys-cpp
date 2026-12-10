#ifndef KYS_SRC_APPLICATION_H
#define KYS_SRC_APPLICATION_H

#include "UiSdlDriver.h"
#include <string>

class Application
{
public:
    void start();

    bool iterate();

    void enqueueEvent(const SDL_Event& event);

    void config();

    std::string renderer_, title_;

private:
    UiSdlDriver driver_;
    UiSession session_{ driver_.driver() };

    UiTask<void> serveSystemRequests();
    UiTask<int> showSystemExit(UiFlow& ui, bool inGame);
};

#endif // KYS_SRC_APPLICATION_H
