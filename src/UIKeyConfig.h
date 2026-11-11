#pragma once
#include "Menu.h"
#include "UiFlow.h"

class UIKeyConfig : public MenuText
{
public:
    [[nodiscard]] UiTask<void> selectAction(UiFlow ui, int selection);

    struct Keys
    {
        int Left = K_A, Up = K_W, Right = K_D, Down = K_S;
        int Light = K_J, Heavy = K_I, Long = K_K, Slash = K_M;
        int Item = K_P;
    };

    UIKeyConfig();

    virtual ~UIKeyConfig() { }

    static Keys* getKeyConfig()
    {
        static Keys k;
        return &k;
    }

    static void readFromString(std::string str);
    static std::string toString();

private:
    Keys key_;
    std::string keyToString(int k);
};
