#ifndef KYS_SRC_BATTLE_SCENE_MAP_STATE_H
#define KYS_SRC_BATTLE_SCENE_MAP_STATE_H

#include "BiomeKit.h"
#include "ChessGameContent.h"
#include "Point.h"
#include "Types.h"

struct TextureWarpper;

class BattleSceneMapState
{
public:
    void initialize(int coordCount);
    void loadBattlefield(
        const KysChess::ChessBattlefieldDefinition& battlefield,
        KysChess::BiomeThemeOverride theme = KysChess::BiomeThemeOverride::None);
    void makeEarthTexture(int renderCenterX, int renderCenterY, bool extendedForPaper = false);
    bool ensurePaperEarthTexture(int renderCenterX, int renderCenterY);
    bool ensureClassicEarthTexture(int renderCenterX, int renderCenterY);

    const KysChess::BiomeKitScenePlan& biomeKitPlan() const
    {
        return biome_kit_plan_;
    }

    static TextureWarpper* resolveBiomeKitTexture(KysChess::BiomeKitSpriteRef ref);

    bool isOutLine(int x, int y);
    bool isBuilding(int x, int y);
    Pointf pos45To90(int x, int y) const;
    Point pos90To45(double x, double y) const;

private:
    Point positionOnWholeEarth(int x, int y, int renderCenterX, int renderCenterY) const;

    int coordCount_ = 0;
    bool earth_extended_for_paper_{};
    KysChess::BiomeKitScenePlan biome_kit_plan_;
    MapSquareInt buildingLayer_;
};

#endif // KYS_SRC_BATTLE_SCENE_MAP_STATE_H
