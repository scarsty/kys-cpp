#pragma once
#include "Menu.h"
#include "UiFlow.h"
#include <array>

class UISave : public MenuText
{
public:
    void onPresentation() override
    {
        Menu::onPresentation();
        refreshEntries();
        if (mode_ == 1)
        {
            childs_[static_cast<int>(Slot::Auto)]->setVisible(false);
        }
    }

    [[nodiscard]] UiTask<void> selectSlot(UiFlow ui, int selection);

    UISave();
    ~UISave();

    enum class Slot
    {
        Auto = 4,
    };

    void setMode(int m) { mode_ = m; }

    void refreshEntries();

    void draw() override;

    [[nodiscard]] static UiTask<bool> load(UiFlow& ui, int r);
    static void save(UiFlow& ui, int r);

    static void autoSave(UiFlow& ui)
    {
        save(ui, static_cast<int>(Slot::Auto));
    }

    [[nodiscard]] static UiTask<bool> loadAuto(UiFlow& ui)
    {
        co_return co_await load(ui, static_cast<int>(Slot::Auto));
    }

private:
    int mode_ = 0;    //0为读档，1为存档

    struct SlotDisplay
    {
        std::string timestamp;
        std::string status;
    };

    std::array<SlotDisplay, 5> slotDisplay_{ };
};
