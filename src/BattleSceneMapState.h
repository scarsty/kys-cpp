#ifndef KYS_SRC_BATTLE_SCENE_MAP_STATE_H
#define KYS_SRC_BATTLE_SCENE_MAP_STATE_H

#include "BiomeKit.h"
#include "ChessGameContent.h"
#include "Point.h"
#include "Types.h"

#include <cstdint>
#include <optional>
#include <vector>

struct TextureWarpper;

class BattleSceneMapState
{
public:
    void initialize(int coordCount);
    void loadBattlefield(const KysChess::ChessBattlefieldDefinition& battlefield);
    void makeEarthTexture(int renderCenterX, int renderCenterY, bool extendedForPaper = false);
    bool ensurePaperEarthTexture(int renderCenterX, int renderCenterY);
    bool ensureClassicEarthTexture(int renderCenterX, int renderCenterY);

    const KysChess::BiomeKitScenePlan* biomeKitPlan() const
    {
        return biome_kit_plan_ ? &*biome_kit_plan_ : nullptr;
    }

    static TextureWarpper* resolveBiomeKitTexture(KysChess::BiomeKitSpriteRef ref);

    bool isOutLine(int x, int y);
    bool isBuilding(int x, int y);
    Pointf pos45To90(int x, int y) const;
    Point pos90To45(double x, double y) const;

    MapSquareInt& earthLayer() { return earthLayer_; }

    MapSquareInt& buildingLayer() { return buildingLayer_; }

    const MapSquareInt& earthLayer() const { return earthLayer_; }

    const MapSquareInt& buildingLayer() const { return buildingLayer_; }

private:
    Point positionOnWholeEarth(int x, int y, int renderCenterX, int renderCenterY) const;

    int coordCount_ = 0;
    int battlefieldId_ = -1;
    bool earth_extended_for_paper_{};
    std::optional<KysChess::BiomeKitScenePlan> biome_kit_plan_;
    MapSquareInt earthLayer_;
    MapSquareInt buildingLayer_;
};

#endif // KYS_SRC_BATTLE_SCENE_MAP_STATE_H
