#pragma once
#include "Cloud.h"
#include "Save.h"
#include "Scene.h"
#include <memory>

namespace KysChess
{
class ChessMod;
}

class SubScene final : public Scene
{
public:
    explicit SubScene(SceneEntry entry);
    ~SubScene() override;
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    SubMapInfo* getMapInfo() const { return submap_info_; }

    void changeExitMusic(int music) { exit_music_ = music; }
    void setViewPosition(int x, int y)
    {
        view_x_ = x;
        view_y_ = y;
    }

    void setManViewPosition(int x, int y)
    {
        setManPosition(x, y);
        setViewPosition(x, y);
    }

    void tryWalk(int x, int y);

    void forceManPic(int pic) { force_man_pic_ = pic; }

    void forceExit();
    void forceJumpSubScene(int mapId, int x, int y);

private:
    int view_x_{ }, view_y_{ };
    static constexpr int MAN_PIC_0 = 2501;
    static constexpr int MAN_PIC_COUNT = 7;
    int submap_id_{ };
    SubMapInfo* submap_info_{ };
    int exit_music_{ };
    int force_man_pic_ = -1;
    int initialEvent_;
    std::unique_ptr<KysChess::ChessMod> chess_mod_;
    CloudGroup* cloud_group_{ };
    UiRect preparation_button_{ 1032, 20, 216, 60 };

    void setID(int id);
    void drawBackground() override;
    bool onEvent(EngineEvent& event) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    UiTask<bool> checkEvent(UiFlow& ui, int x, int y, int facing = Towards_None, int itemId = -1);
    bool isBuilding(int x, int y);
    bool isWater(int x, int y);
    bool isCanPassEvent1(int x, int y);
    bool isCannotPassEvent(int x, int y);
    bool isFall(int x, int y);
    bool isExit(int x, int y);
    bool isJumpSubScene(int x, int y);
    bool canWalk(int x, int y) override;

    int calManPic() const { return MAN_PIC_0 + towards_ * MAN_PIC_COUNT + step_; }
    void reDrawEarthTexture();
    UiTask<void> openQuickChessMenu(UiFlow& ui);
    UiTask<void> initialize(UiFlow ui);
    UiTask<void> advance(UiFlow ui) override;
    UiTask<void> animate(UiFlow ui);
    UiTask<void> interact(UiFlow ui);
    UiTask<void> openSystemMenu(UiFlow ui);
};
