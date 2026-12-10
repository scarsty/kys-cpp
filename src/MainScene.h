#ifndef KYS_SRC_MAIN_SCENE_H
#define KYS_SRC_MAIN_SCENE_H

#include "Cloud.h"
#include "Object.h"
#include "Scene.h"
#include "Types.h"

class MainScene final : public Scene
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);
    MainScene();

    static MainScene* getInstance()
    {
        static MainScene instance;
        return &instance;
    }

    void requestSubScene(SceneEntry entry);

private:
    MapSquare<Object> earth_layer_, surface_layer_, building_layer_;
    MapSquareInt build_x_layer_, build_y_layer_;
    bool data_readed_{ };
    std::optional<SceneEntry> pendingEntry_;
    CloudGroup* cloud_group_{ };

    static constexpr int MAN_PIC_0 = 2501;
    static constexpr int MAN_PIC_COUNT = 7;
    static constexpr int REST_PIC_0 = 2529;
    static constexpr int REST_PIC_COUNT = 6;
    static constexpr int SHIP_PIC_0 = 3715;
    static constexpr int SHIP_PIC_COUNT = 4;
    static constexpr int BEGIN_REST_TIME = 200;
    static constexpr int REST_INTERVAL = 15;

    void divide2(MapSquareInt& source, MapSquare<Object>& destination);
    void ensureDataLoaded();
    void drawBackground() override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void tryWalk(int x, int y);
    bool isBuilding(int x, int y);
    int isWater(int x, int y);
    bool canWalk(int x, int y) override;
    bool isEntrance(int x, int y);

    bool inNorth() const { return man_x_ + man_y_ <= 220; }

    UiTask<bool> checkEntrance(UiFlow& ui, int x, int y);
    UiTask<void> enterPendingSubScene(UiFlow ui);
    UiTask<void> advance(UiFlow ui) override;
    UiTask<void> animate(UiFlow ui);
    UiTask<void> openContextMenu(UiFlow ui);
    UiTask<void> openSystemMenu(UiFlow ui);
};

#endif // KYS_SRC_MAIN_SCENE_H
