#ifndef KYS_SRC_SUB_SCENE_H
#define KYS_SRC_SUB_SCENE_H

#include "BattleAtmosphereRenderer.h"
#include "BiomeKit.h"
#include "ChessProgressionPlan.h"
#include "Cloud.h"
#include "Save.h"
#include "Scene.h"
#include <memory>
#include <optional>
#include <string>

namespace KysChess
{
class ChessMod;
struct ChessHubSceneLayout;
}

class SubScene final : public Scene
{
public:
    explicit SubScene(SceneEntry entry);
    ~SubScene() override;
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    SubMapInfo* getMapInfo() const { return submap_info_; }
    int getMapId() const { return submap_id_; }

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

    void forceExit();
    void forceJumpSubScene(int mapId, int x, int y);

private:
    int view_x_{ }, view_y_{ };
    static constexpr int MAN_PIC_0 = 2501;
    static constexpr int MAN_PIC_COUNT = 7;
    int submap_id_{ };
    SubMapInfo* submap_info_{ };
    int exit_music_{ };
    int applied_hub_fight_ = -1;
    bool applied_hub_complete_{ };
    KysChess::ChessStageThemeId applied_hub_theme_{ };
    std::unique_ptr<KysChess::ChessMod> chess_mod_;
    std::optional<KysChess::BiomeKitScenePlan> biome_kit_plan_;
    BattleAtmosphereRenderer atmosphere_;
    std::vector<KysChess::BattleSilhouetteCaster> shadow_casters_;
    CloudGroup* cloud_group_{ };
    UiRect preparation_button_{ 1032, 20, 216, 60 };
    std::optional<Point> walk_target_;
    std::optional<UiPoint> last_motion_pointer_;

    void setID(int id);
    Point resolvePointerTile(UiPoint uiPosition, int refX, int refY);
    void updateHoverCursor(UiPoint uiPosition);
    void approachGoTable(const KysChess::ChessHubSceneLayout& hub);
    void syncChessHubScene(bool allowReposition = true);
    void drawBackground() override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    UiTask<bool> checkEvent(UiFlow& ui, int x, int y, int facing = Towards_None);
    bool isBuilding(int x, int y);
    bool isWater(int x, int y);
    bool isCanPassEvent1(int x, int y);
    bool isCannotPassEvent(int x, int y);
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

#endif // KYS_SRC_SUB_SCENE_H
