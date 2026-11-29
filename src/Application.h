#pragma once
#include "UiSession.h"

class Application
{
public:
    bool start();
    UiSession session;

private:
    void config();
};
