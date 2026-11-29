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
    virtual void onConfirm(UiActions& actions, UiFlow& ui) override;
    UiTask<void> confirmSelection(UiFlow& ui);

    static UiTask<bool> loadSlot(UiFlow& ui, int r);
    static void save(UiFlow& ui, int r);
    static void autoSave(UiFlow& ui) { save(ui, AUTO_SAVE_ID); }
};

