#pragma once
#include "Menu.h"
#include "Widget.h"
#include "UISave.h"
#include "UiFlow.h"

class TitleScene : public Widget
{
public:
    UiBackground backgroundPolicy() const override { return UiBackground::None; }
    [[nodiscard]] UiTask<void> run(UiFlow& ui);

    [[nodiscard]] UiTask<void> act(UiFlow& ui, int r);

    TitleScene();
    ~TitleScene();

    virtual void drawBackground() override;

    std::unique_ptr<MenuText> menu_;
    std::unique_ptr<UISave> menu_load_;

    int count_ = 0;
    int head_id_ = 0;

    int head_x_, head_y_;

    int battle_mode_ = 0;
    bool hide_title_art_for_external_save_ = false;
#ifdef __EMSCRIPTEN__
    bool overlay_dismissed_ = false;
#endif

private:
    [[nodiscard]] UiTask<void> runExternalSaveFlow(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveSlot(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveAction(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> exportExternalSaveSlot(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> importExternalSaveSlot(UiFlow& ui, int slot);
};
