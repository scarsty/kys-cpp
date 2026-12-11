#ifndef KYS_SRC_BATTLE_SCENE_UNIT_STORE_H
#define KYS_SRC_BATTLE_SCENE_UNIT_STORE_H

#include "BattlePostBattleSummary.h"
#include "Point.h"
#include "battle/BattleRuntimeSession.h"

#include <array>
#include <cassert>
#include <optional>
#include <span>
#include <vector>

struct TextureGroup;

struct PaperFacingState
{
    int bank = -1;
    int actType = -1;
    int frame{};
    int update(Pointf direction, Pointf forward, Pointf right, int nextActType, int nextFrame);
};

struct BattleSceneUnitPresentationState
{
    int unitId = -1;
    int shake = 0;
    std::array<int, 5> fightFrames{ };
    TextureGroup* fightGroup{};
    float roleInfoAnchorZ{};
    mutable PaperFacingState paperFacing;
    int combatRevealFrames{ };
    std::optional<KysChess::Battle::BattleMovementPhysicsState> postBattleMotion;
};

class BattleSceneUnitStore
{
public:
    std::vector<int> initialize(const KysChess::Battle::BattleRuntimeSession& runtimeSession);
    std::vector<int> synchronizeRuntimeUnits();
    void resetPaperFacing();

    const BattleSceneUnitPresentationState& requirePresentation(int unitId) const;
    BattleSceneUnitPresentationState& requirePresentation(int unitId);
    const KysChess::Battle::BattleRuntimeUnit& requireRuntimeUnit(int unitId) const;
    Pointf presentationPosition(int unitId) const;
    void advancePostBattleMotion();

    auto runtimeUnits() const
    {
        assert(runtime_session_ != nullptr);
        return runtime_session_->runtimeUnits();
    }


    void setUnitShake(int unitId, int shake);
    void setFightFrames(int unitId, std::array<int, 5> fightFrames);
    void decreaseTransientPresentationState();
    void updateCombatVisibility(std::span<const KysChess::Battle::BattleGameplayEvent> events);
    bool combatVisible(int unitId) const;
    BattlePostBattleSummary makePostBattleSummary(int battleResult) const;

private:
    const KysChess::Battle::BattleRuntimeSession* runtime_session_ = nullptr;
    std::vector<BattleSceneUnitPresentationState> presentation_;
};

#endif // KYS_SRC_BATTLE_SCENE_UNIT_STORE_H
