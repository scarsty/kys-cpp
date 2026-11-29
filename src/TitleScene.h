#pragma once
#include "Scene.h"
#include "Menu.h"
#include "UISave.h"

class TitleScene : public Scene
{
public:
    TitleScene();
    ~TitleScene();

    virtual void draw() override;
    virtual UiTask<void> dealEvent(EngineEvent& e) override;

    virtual UiTask<void> onEntrance() override;

    std::shared_ptr<Menu> menu_;

    int count_ = 0;
    int head_id_ = 0;

    int head_x_, head_y_;

    int battle_mode_ = 0;

private:
    static int getTitleTextureID(int battle_mode);
    static int getTitleTextureY(int texture_id);
};

