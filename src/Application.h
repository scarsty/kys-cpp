#pragma once
#include "UiSession.h"
#include <string>

class Application
{
public:
    Application();
    virtual ~Application();
    bool start();
    UiSession session;
    void config();

    std::string renderer_, title_;
};
