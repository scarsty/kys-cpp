#pragma once
#include "Menu.h"

class UISave : public MenuText
{
public:
    UISave();
    ~UISave();
private:
    enum
    {
        AUTO_SAVE_ID = 11,
    };

    int mode_ = 0;  //0为读档，1为存档
public:
    void setMode(int m) { mode_ = m; }

    UiTask<void> onEntrance() override;
    virtual UiTask<void> onPressedOK() override;

    static UiTask<bool> loadSlot(int r);
    static void save(int r);
    static void autoSave() { save(AUTO_SAVE_ID); }
};

