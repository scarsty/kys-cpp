#include "ChessPreparedBattleAnalysis.h"

#include "BattleSetupFactory.h"
#include "battle/BattleCoreEffects.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <ranges>
#include <set>
#include <utility>

namespace KysChess
{
namespace
{

std::vector<ChessComboMetadata> activeTeamSynergies(
    const ChessGameContent& content,
    std::span<const ResolvedChessCombo> combos,
    std::optional<EffectDescriptionStyle> descriptionStyle)
{
    std::vector<ChessComboMetadata> result;
    for (const auto& resolved : combos)
    {
        if (resolved.activeThresholdIndex < 0)
        {
            continue;
        }
        const auto definition = std::ranges::find(
            content.combos(),
            resolved.id,
            &ComboDef::id);
        assert(definition != content.combos().end());
        if (descriptionStyle)
        {
            result.push_back(chessComboMetadata(
                content,
                *definition,
                resolved.physicalMemberCount,
                resolved.effectiveMemberCount,
                resolved.activeThresholdIndex,
                resolved.nextThresholdIndex,
                resolved.contributions,
                *descriptionStyle,
                resolved.requiredCounts));
            continue;
        }

        ChessComboMetadata metadata;
        metadata.comboId = definition->id;
        metadata.name = definition->name;
        metadata.physicalCount = resolved.physicalMemberCount;
        metadata.effectiveCount = resolved.effectiveMemberCount;
        metadata.activeThresholdIndex = resolved.activeThresholdIndex;
        metadata.nextThresholdIndex = resolved.nextThresholdIndex;
        metadata.active = true;
        for (int index = 0; index < static_cast<int>(definition->thresholds.size()); ++index)
        {
            const auto& threshold = definition->thresholds[index];
            metadata.thresholds.push_back({
                .requiredCount = resolved.requiredCounts[index],
                .name = threshold.name,
                .active = index <= resolved.activeThresholdIndex,
            });
        }
        result.push_back(std::move(metadata));
    }
    return result;
}

void populateAbilities(const ChessGameContent& content, const PreparedChessBattle& prepared,
    const std::array<std::vector<ResolvedChessCombo>, 2>& teamCombos,
    EffectDescriptionStyle descriptionStyle, std::span<ChessPreparedBattleUnitAnalysis> units,
    const Battle::BattleRuntimeState* runtime = nullptr)
{
    for (auto& unit : units)
    {
        ChessAbilityLoadout loadout{
            .equipmentItemIds = {unit.weaponItemId, unit.armorItemId},
            .neigongIds = &prepared.obtainedNeigongIdsByTeam[unit.team],
            .stats = unit.initializedCombatStats.value_or(unit.baselineStats),
            .statsIncludeLoadoutBonuses = unit.initializedCombatStats.has_value(),
        };
        if (runtime)
        {
            loadout.attackSpeedBonusPct = Battle::effectAdjustedAttribute(
                *runtime, unit.unitId, BattleAttribute::AttackSpeed, 0);
        }
        for (const auto& synergy : teamCombos[unit.team])
        {
            if (synergy.activeThresholdIndex < 0
                || !std::ranges::any_of(synergy.contributions, [&](const auto& contribution) {
                    return std::ranges::contains(contribution.unitIds, unit.unitId);
                })) continue;
            const auto combo = std::ranges::find(content.combos(), synergy.id, &ComboDef::id);
            assert(combo != content.combos().end());
            loadout.activeComboRules.push_back(combo->thresholds[synergy.activeThresholdIndex].rules);
        }
        unit.abilities = chessAbilitiesForRoleStar(content, *content.role(unit.roleId),
            unit.star, descriptionStyle, loadout, unit.tier);
    }
}

void appendSkillAssets(
    const ChessGameContent& content,
    ChessPreparedBattleAssetIds& assets,
    std::set<int>& seenMagicIds,
    const Battle::BattleActionSkillSeed& skill)
{
    if (skill.id < 0 || !seenMagicIds.insert(skill.id).second)
    {
        return;
    }
    const auto* magic = content.magic(skill.id);
    if (skill.soundId >= 0)
    {
        assets.attackSoundIds.push_back(skill.soundId);
    }
    if (magic && magic->HitSoundID >= 0)
    {
        assets.impactSoundIds.push_back(magic->HitSoundID);
    }
    else if (skill.visualEffectId >= 0)
    {
        assets.impactSoundIds.push_back(skill.visualEffectId);
    }
    assets.visualEffectIds.push_back(magic->BattleVisualEffectID);
}

}  // namespace

ChessPreparedBattleAnalysis analyzeChessChallengeEnemies(
    const ChessGameContent& content, const BalanceConfig::ChallengeDef& challenge)
{
    PreparedChessBattle preview;
    preview.kind = PreparedChessBattleKind::Standalone;
    for (const auto& enemy : challenge.enemies)
        preview.units.push_back({.unitId = static_cast<int>(preview.units.size()) + 1,
            .roleId = enemy.roleId, .team = 1, .star = enemy.star,
            .weaponItemId = enemy.weaponId, .armorItemId = enemy.armorId,
            .tier = content.role(enemy.roleId)->Cost});
    return analyzePreparedChessBattle(preview, content, kChessBattleFrameLimit, EffectDescriptionStyle::Compact);
}

std::array<std::vector<ChessComboMetadata>, 2> preparedChessBattleSynergies(
    const PreparedChessBattle& prepared,
    const ChessGameContent& content)
{
    const auto input = BattleSetupFactory::build(prepared, content, kChessBattleFrameLimit);
    return {
        activeTeamSynergies(content, Battle::resolveBattleSetupCombos(input.setup.allyRoster, input.setup), std::nullopt),
        activeTeamSynergies(content, Battle::resolveBattleSetupCombos(input.setup.enemyRoster, input.setup), std::nullopt),
    };
}

ChessPreparedBattleAnalysis projectPreparedChessBattle(
    const PreparedChessBattle& prepared,
    const ChessGameContent& content)
{
    ChessPreparedBattleAnalysis result;
    result.identity.kind = prepared.kind;
    result.identity.stableBattleId = prepared.stableBattleId;
    result.identity.chosenMapId = prepared.chosenMapId;
    result.identity.battleSeed = prepared.battleSeed;
    if (prepared.chosenMapId >= 0)
    {
        result.identity.chosenMapName = chessBattleMapDisplayName(content, prepared.chosenMapId);
    }
    for (const int mapId : prepared.mapCandidates)
    {
        result.identity.mapCandidates.push_back({
            mapId,
            chessBattleMapDisplayName(content, mapId),
        });
    }
    const auto formation = prepared.chosenMapId < 0 && !prepared.mapCandidates.empty()
        ? prepared.units
        : BattleSetupFactory::resolvePreparedFormation(prepared, content);
    for (const auto& source : formation)
    {
        const auto* role = content.role(source.roleId);
        assert(role);
        ChessPreparedBattleUnitAnalysis unit;
        unit.unitId = source.unitId;
        unit.chessInstanceId = source.chessInstanceId;
        unit.roleId = source.roleId;
        unit.name = role->Name;
        unit.team = source.team;
        unit.star = source.star;
        unit.tier = source.tier;
        unit.fightsWon = source.fightsWon;
        unit.x = source.x;
        unit.y = source.y;
        unit.headId = role->HeadID;
        unit.weaponItemId = source.weaponItemId;
        unit.weaponName = chessItemDisplayName(content, source.weaponItemId);
        unit.armorItemId = source.armorItemId;
        unit.armorName = chessItemDisplayName(content, source.armorItemId);
        result.units.push_back(std::move(unit));
    }
    return result;
}

ChessPreparedBattleAnalysis analyzePreparedChessBattle(
    const PreparedChessBattle& prepared,
    const ChessGameContent& content,
    int maximumFrames,
    std::optional<EffectDescriptionStyle> descriptionStyle)
{
    auto result = projectPreparedChessBattle(prepared, content);
    result.baselineStatsNote = "已計入星級與勝場成長；羈絆與裝備特殊效果另見隊伍羈絆及裝備說明";
    result.initializedStatsNote = "已計入星級、勝場成長、羈絆、內功與裝備特殊效果的開戰數值";
    for (std::size_t index = 0; index < prepared.units.size(); ++index)
    {
        const auto& source = prepared.units[index];
        auto& unit = result.units[index];
        unit.baselineStats = chessPreparedUnitBaselineStats(content, source);
    }

    if (prepared.chosenMapId < 0 && !prepared.mapCandidates.empty())
    {
        std::array<std::vector<ChessComboResolverUnit>, 2> roster;
        for (const auto& unit : prepared.units)
            roster[unit.team].push_back({unit.roleId, unit.star, unit.tier,
                unit.weaponItemId, unit.armorItemId, unit.unitId});
        const std::array teamCombos{
            resolveChessRosterCombos(content, roster[0], prepared.comboModifiersByTeam[0]),
            resolveChessRosterCombos(content, roster[1], prepared.comboModifiersByTeam[1]),
        };
        result.allySynergies = activeTeamSynergies(content, teamCombos[0], descriptionStyle);
        result.enemySynergies = activeTeamSynergies(content, teamCombos[1], descriptionStyle);
        if (descriptionStyle)
            populateAbilities(content, prepared, teamCombos, *descriptionStyle, result.units);
        return result;
    }

    auto input = BattleSetupFactory::build(
        prepared,
        content,
        maximumFrames);
    const std::array teamCombos{
        Battle::resolveBattleSetupCombos(input.setup.allyRoster, input.setup),
        Battle::resolveBattleSetupCombos(input.setup.enemyRoster, input.setup),
    };
    result.allySynergies = activeTeamSynergies(content, teamCombos[0], descriptionStyle);
    result.enemySynergies = activeTeamSynergies(content, teamCombos[1], descriptionStyle);

    std::set<int> seenMagicIds;
    for (const auto& setupUnit : input.units)
    {
        auto unit = std::ranges::find(
            result.units,
            setupUnit.unitId,
            &ChessPreparedBattleUnitAnalysis::unitId);
        assert(unit != result.units.end());
        unit->x = setupUnit.gridX;
        unit->y = setupUnit.gridY;
        unit->skillNames = setupUnit.skillNames;
        assert(setupUnit.actionPlan);
        appendSkillAssets(
            content,
            result.presentationAssets,
            seenMagicIds,
            setupUnit.actionPlan->normalSkill);
        appendSkillAssets(
            content,
            result.presentationAssets,
            seenMagicIds,
            setupUnit.actionPlan->ultimateSkill);
    }

    auto creation = Battle::BattleRuntimeSession::createInitialized(std::move(input));
    std::set<int> seenEffectIds(result.presentationAssets.visualEffectIds.begin(), result.presentationAssets.visualEffectIds.end());
    for (const auto& bound : creation.session.runtime().effectRules.rules())
    {
        for (const auto& action : bound.rule().actions)
        {
            const auto* attack = std::get_if<ModifyAttackAction>(&action.value);
            if (attack && attack->independentProjectile
                && seenEffectIds.insert(attack->independentProjectile->visualEffectId).second)
            {
                result.presentationAssets.visualEffectIds.push_back(attack->independentProjectile->visualEffectId);
                result.presentationAssets.impactSoundIds.push_back(attack->independentProjectile->visualEffectId);
            }
        }
    }

    for (auto& unit : result.units)
    {
        const auto& runtimeUnit = creation.session.requireRuntimeUnit(unit.unitId);
        const auto delta = std::ranges::find(
            creation.initialization.roleDeltas,
            unit.unitId,
            &Battle::BattleInitializationRoleDelta::unitId);
        assert(delta != creation.initialization.roleDeltas.end());
        unit.name = runtimeUnit.name;
        unit.headId = runtimeUnit.headId;
        unit.skillNames = runtimeUnit.skillNames;
        unit.initializedCombatStats = chessInitializedCombatStats(*delta);
        unit.initializedStatDelta = chessStatDelta(
            *unit.initializedCombatStats,
            unit.baselineStats);
    }
    if (descriptionStyle)
        populateAbilities(content, prepared, teamCombos, *descriptionStyle, result.units, &creation.session.runtime());
    result.combatInitialized = true;
    return result;
}

}  // namespace KysChess
