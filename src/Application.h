#pragma once
#include <string>

class Application
{
public:
    Application();
    virtual ~Application();
    int run(bool showcase = false);
    void config();

    std::string renderer_, title_;
};
