#pragma once
#include "UiFlow.h"
#include "Scene.h"
#include "Menu.h"
#include "UISave.h"

class TitleScene : public Scene
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    [[nodiscard]] UiTask<void> act(UiFlow& ui, int r);

public:
    TitleScene();
    ~TitleScene();

    virtual void draw() override;

private:
    [[nodiscard]] UiTask<void> runExternalSaveFlow(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveSlot(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveAction(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> exportExternalSaveSlot(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> importExternalSaveSlot(UiFlow& ui, int slot);

public:
    std::shared_ptr<Menu> menu_;
    std::shared_ptr<UISave> menu_load_;

    int count_ = 0;
    int head_id_ = 0;

    int head_x_, head_y_;

    int battle_mode_ = 0;
    bool hide_title_art_for_external_save_ = false;
#ifdef __EMSCRIPTEN__
    bool overlay_dismissed_ = false;
#endif
};
