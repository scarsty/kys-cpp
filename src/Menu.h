#pragma once
#include "UiScreen.h"
#include <string>
#include <vector>

class MenuText : public UiScreen<int>
{
public:
    explicit MenuText(std::vector<std::string> items, int fontSize = 24);
    void arrange(int x, int y, int incrementX, int incrementY);
};
