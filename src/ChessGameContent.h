#ifndef KYS_SRC_CHESS_GAME_CONTENT_H
#define KYS_SRC_CHESS_GAME_CONTENT_H

#include "ChessBalance.h"
#include "ChessBattleEffectTypes.h"
#include "ChessCombo.h"
#include "ChessEquipment.h"
#include "ChessNeigong.h"
#include "ChessReplayHash.h"
#include "Types.h"
#include "battle/BattleAttackDelivery.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KysChess
{

ChessSha256 statusBehaviorContentFingerprint(
    const StatusBehaviorDefinition& behavior);

struct ChessRoleDefinition : RoleSave
{
};

struct ChessMagicDefinition
{
    int ID = 0;
    std::string Name;
    int MagicType = 0;    // 1-Fist, 2-Sword, 3-Blade, 4-Special
    int HurtType = 0;     // 0-Normal, 1-Drain MP
    int SelectDistance = 0;
    Battle::BattleAttackForm AttackForm = Battle::BattleAttackForm::Melee;
    int BattleProjectileSpeedPct = 100;
    int BattleVisualEffectID = -1;
    int AttackSoundID = -1;
    int HitSoundID = -1;
};

struct ChessItemDefinition
{
    int id = -1;
    int magicId = -1;
    int equipType = -1;
    int itemType = -1;
    std::string name;

    auto operator<=>(const ChessItemDefinition&) const = default;
};

enum class ChessBattlefieldBiomeArchetype : std::uint8_t
{
    Auto,
    PalaceCourtyard,
    MountainCave,
};

struct ChessBattlefieldDefinition
{
    int id = -1;
    std::vector<std::int16_t> layers;
    ChessBattlefieldBiomeArchetype biomeArchetype = ChessBattlefieldBiomeArchetype::Auto;

    auto operator<=>(const ChessBattlefieldDefinition&) const = default;
};

struct ChessBattleMapDefinition
{
    int id = -1;
    int battlefieldId = -1;
    int musicId = -1;
    std::string name;
    std::vector<int> teammateRoleIds;
    std::vector<int> teammateX;
    std::vector<int> teammateY;
    std::vector<int> enemyRoleIds;
    std::vector<int> enemyX;
    std::vector<int> enemyY;

    auto operator<=>(const ChessBattleMapDefinition&) const = default;
};

struct ChessGameContentData
{
    Difficulty difficulty = Difficulty::Easy;
    BalanceConfig balance;
    Battle::BattleAttackTagConfig attackTags;
    std::map<int, ChessRoleDefinition> roles;
    std::map<int, ChessMagicDefinition> magics;
    std::map<int, ChessItemDefinition> items;
    std::vector<int> poolRoleIds;
    std::vector<ComboDef> combos;
    std::vector<EquipmentDef> equipment;
    std::vector<EquipmentSynergyDef> equipmentSynergies;
    NeigongConfig neigongConfig;
    std::vector<NeigongDef> neigong;
    std::vector<ChessMagicEffectDefinition> magicEffects;
    std::map<int, ChessBattleMapDefinition> battleMaps;
    std::map<int, ChessBattlefieldDefinition> battlefields;
};

struct ChessRoleCombatBase
{
    int hp{};
    int attack{};
    int defence{};
    int speed{};
};

struct ChessRoleCastSlots
{
    std::pair<const ChessMagicDefinition*, int> normal;
    std::pair<const ChessMagicDefinition*, int> ultimate;
    bool hasTwoAuthoredSkills{};
};

class ChessGameContent
{
public:
    explicit ChessGameContent(ChessGameContentData data, std::string gameVersion = "dev");

    Difficulty difficulty() const { return data_->difficulty; }

    const BalanceConfig& balance() const { return data_->balance; }
    const Battle::BattleAttackTagConfig& attackTags() const { return data_->attackTags; }

    const std::map<int, ChessRoleDefinition>& roles() const { return data_->roles; }

    const std::map<int, ChessMagicDefinition>& magics() const { return data_->magics; }

    const std::map<int, ChessItemDefinition>& items() const { return data_->items; }

    const std::vector<int>& poolRoleIds() const { return data_->poolRoleIds; }

    const std::vector<ComboDef>& combos() const { return data_->combos; }

    const std::vector<EquipmentDef>& equipment() const { return data_->equipment; }

    const std::vector<EquipmentSynergyDef>& equipmentSynergies() const { return data_->equipmentSynergies; }

    const NeigongConfig& neigongConfig() const { return data_->neigongConfig; }

    const std::vector<NeigongDef>& neigong() const { return data_->neigong; }

    const std::vector<ChessMagicEffectDefinition>& magicEffects() const { return data_->magicEffects; }

    const std::map<int, ChessBattleMapDefinition>& battleMaps() const { return data_->battleMaps; }

    const std::map<int, ChessBattlefieldDefinition>& battlefields() const { return data_->battlefields; }

    const std::string& gameVersion() const { return gameVersion_; }

    const ChessSha256& contentFingerprint() const { return contentFingerprint_; }

    std::shared_ptr<const ChessGameContent> withGameVersion(std::string gameVersion) const;

    const ChessRoleDefinition* role(int roleId) const;
    int effectiveTier(int roleId, int backboneConvertedRoleId) const;
    const ChessRoleCombatBase* backboneCombatBase(int roleId) const;
    ChessRoleCombatBase roleCombatBase(const ChessRoleDefinition& role, int tier) const;
    std::optional<ChessRoleCastSlots> roleCastSlots(const ChessRoleDefinition& role, int star, int tier) const;
    const ChessMagicDefinition* magic(int magicId) const;
    const ChessMagicEffectDefinition* magicEffect(int magicId) const;
    const ChessItemDefinition* item(int itemId) const;

private:
    struct BackboneConversion
    {
        ChessRoleCombatBase stats;
        std::array<std::optional<ChessRoleCastSlots>, ROLE_MAGIC_COUNT / SLOTS_PER_STAR> castSlots;
    };
    using BackboneConversions = std::map<int, BackboneConversion>;
    BackboneConversions buildBackboneConversions() const;

    std::shared_ptr<const ChessGameContentData> data_;
    std::shared_ptr<const BackboneConversions> backboneConversions_;
    ChessSha256 contentFingerprint_{ };
    std::string gameVersion_;
};

std::vector<std::pair<const ChessMagicDefinition*, int>> chessRoleMagicsForStar(
    const ChessGameContent& content,
    const ChessRoleDefinition& role,
    int star);

}    //namespace KysChess

#endif // KYS_SRC_CHESS_GAME_CONTENT_H
