#ifndef KYS_SRC_MENU_H
#define KYS_SRC_MENU_H

#include "UiScreen.h"
#include <string>
#include <vector>

class MenuText : public UiScreen<int>
{
public:
    explicit MenuText(std::vector<std::string> items, int fontSize = 24);
    void arrange(int x, int y, int incrementX, int incrementY);
};

#endif // KYS_SRC_MENU_H
