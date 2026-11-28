#include "ChessJsonCodec.h"

#include "ChessActionText.h"
#include "ChessAsciiBoard.h"
#include "ChessBattleAnalysis.h"
#include "ChessBattlePlanner.h"
#include "ChessCatalogQueries.h"
#include "ChessEffectDescription.h"
#include "ChessGameQueries.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessReplayJson.h"
#include "ChessRewardRules.h"
#include "ChessRuntimeConstants.h"

#include <glaze/json.hpp>

#include <algorithm>
#include <cassert>
#include <charconv>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>

namespace KysChess::ProtocolDetail
{

std::optional<ObservationDetail> parseObservationDetail(std::string_view value)
{
    if (value == "compact") return ObservationDetail::Compact;
    if (value == "full") return ObservationDetail::Full;
    return std::nullopt;
}

std::optional<ActionResponseDetail> parseActionResponseDetail(std::string_view value)
{
    if (value == "summary") return ActionResponseDetail::Summary;
    if (value == "compact") return ActionResponseDetail::Compact;
    if (value == "full") return ActionResponseDetail::Full;
    return std::nullopt;
}

std::optional<PreparedBattleDetail> parsePreparedBattleDetail(std::string_view value)
{
    if (value == "summary") return PreparedBattleDetail::Summary;
    if (value == "compact") return PreparedBattleDetail::Compact;
    if (value == "full") return PreparedBattleDetail::Full;
    return std::nullopt;
}

std::optional<CatalogDetail> parseCatalogDetail(std::string_view value)
{
    if (value == "compact") return CatalogDetail::Compact;
    if (value == "full") return CatalogDetail::Full;
    return std::nullopt;
}

std::optional<ComboInspectionDetail> parseComboInspectionDetail(std::string_view value)
{
    if (value == "summary") return ComboInspectionDetail::Summary;
    if (value == "full") return ComboInspectionDetail::Full;
    return std::nullopt;
}

std::optional<BattleReportDetail> parseBattleReportDetail(std::string_view value)
{
    if (value == "summary") return BattleReportDetail::Summary;
    if (value == "compact") return BattleReportDetail::Compact;
    if (value == "full") return BattleReportDetail::Full;
    return std::nullopt;
}

std::optional<BattleEventDetail> parseBattleEventDetail(std::string_view value)
{
    if (value == "compact") return BattleEventDetail::Compact;
    if (value == "full") return BattleEventDetail::Full;
    return std::nullopt;
}

std::optional<Difficulty> parseDifficulty(std::string_view value)
{
    if (value == "easy") return Difficulty::Easy;
    if (value == "normal") return Difficulty::Normal;
    if (value == "hard") return Difficulty::Hard;
    return std::nullopt;
}

std::optional<std::uint64_t> parseSeed(std::string_view value)
{
    if (value.size() != 18 || !value.starts_with("0x"))
    {
        return std::nullopt;
    }
    std::uint64_t seed{};
    const auto result = std::from_chars(value.data() + 2, value.data() + value.size(), seed, 16);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size()
        ? std::optional(seed)
        : std::nullopt;
}

std::string response(
    const glz::raw_json& id,
    bool ok,
    std::string result,
    std::string errorCode,
    std::string errorMessage)
{
    ResponseDto dto;
    dto.id = id;
    dto.ok = ok;
    if (ok)
    {
        dto.result = glz::raw_json(std::move(result));
    }
    else
    {
        dto.error_code = std::move(errorCode);
        dto.error_message = std::move(errorMessage);
    }
    return writeJson(dto);
}

std::string phaseText(ChessSessionPhase phase)
{
    switch (phase)
    {
    case ChessSessionPhase::Management: return "Management";
    case ChessSessionPhase::BattlePreparation: return "BattlePreparation";
    case ChessSessionPhase::BattleResolution: return "BattleResolution";
    case ChessSessionPhase::RewardChoice: return "RewardChoice";
    case ChessSessionPhase::Complete: return "Complete";
    }
    std::unreachable();
}

std::string battleOutcomeId(Battle::BattleOutcome outcome);

RoleStatsDto roleStatsDto(const ChessCalculatedStats& stats)
{
    return {
        stats.maxHp,
        stats.maxMp,
        stats.attack,
        stats.defence,
        stats.speed,
        stats.fist,
        stats.sword,
        stats.knife,
        stats.unusual,
        stats.hiddenWeapon,
    };
}

PieceDto pieceDto(
    const ChessGameContent& content,
    const ChessGameplayObservation& observation,
    const ChessSessionPiece& piece,
    bool full)
{
    const auto* role = content.role(piece.roleId);
    assert(role);
    PieceDto dto{};
    dto.instance_id = piece.instanceId;
    dto.role_id = piece.roleId;
    dto.name = role->Name;
    dto.star = piece.star;
    dto.deployed = piece.deployed;
    dto.fights_won = piece.fightsWon;
    dto.late_bloomer_chosen = piece.lateBloomerChosen;
    dto.cost = content.effectiveTier(piece.roleId, observation.backboneConvertedRoleId);
    if (full || observation.talent == ChessTalentId::Gambler)
    {
        dto.luck_stacks = piece.luckStacks;
        dto.luck_chance_percent = content.balance().talent(observation.talent).luckChance(piece.luckStacks);
    }
    if (!full)
    {
        return dto;
    }
    dto.current_stats = roleStatsDto(chessPieceStats(content, piece, dto.cost));
    dto.current_stats_note = "已計入星級與勝場成長；羈絆與裝備特殊效果於開戰時套用";
    return dto;
}

std::string effectDescriptionRowKindId(EffectDescriptionRowKind kind)
{
    switch (kind)
    {
    case EffectDescriptionRowKind::Field: return "field";
    case EffectDescriptionRowKind::ListItem: return "list_item";
    case EffectDescriptionRowKind::Heading: return "heading";
    case EffectDescriptionRowKind::Prose: return "prose";
    case EffectDescriptionRowKind::Summary: return "summary";
    }
    std::unreachable();
}

std::string effectDescriptionBreakId(EffectDescriptionSemanticBreak semanticBreak)
{
    switch (semanticBreak)
    {
    case EffectDescriptionSemanticBreak::None: return "none";
    case EffectDescriptionSemanticBreak::Block: return "block";
    case EffectDescriptionSemanticBreak::Branch: return "branch";
    case EffectDescriptionSemanticBreak::Sequence: return "sequence";
    case EffectDescriptionSemanticBreak::ActionGroup: return "action_group";
    case EffectDescriptionSemanticBreak::Qualifier: return "qualifier";
    }
    std::unreachable();
}

EffectDescriptionDto effectDescriptionDto(
    const RenderedEffectDescription& description)
{
    EffectDescriptionDto dto;
    dto.sections.reserve(description.sections.size());
    for (const auto& section : description.sections)
    {
        EffectDescriptionSectionDto sectionDto;
        sectionDto.heading = section.heading;
        sectionDto.blocks.reserve(section.blocks.size());
        for (const auto& block : section.blocks)
        {
            EffectDescriptionBlockDto blockDto;
            blockDto.rows.reserve(block.rows.size());
            for (const auto& row : block.rows)
            {
                blockDto.rows.push_back({
                    effectDescriptionRowKindId(row.kind),
                    row.text,
                    row.indent,
                    effectDescriptionBreakId(row.breakBefore),
                });
            }
            sectionDto.blocks.push_back(std::move(blockDto));
        }
        dto.sections.push_back(std::move(sectionDto));
    }
    return dto;
}

AbilityDto abilityDto(
    const ChessAbilityMetadata& metadata,
    CatalogDetail detail = CatalogDetail::Full)
{
    AbilityDto dto;
    dto.magic_id = metadata.magicId;
    dto.name = metadata.name;
    dto.ultimate = metadata.ultimate;
    dto.attack_form = chessAttackFormLabel(metadata.form);
    const bool compact = detail == CatalogDetail::Compact;
    const bool constantPower = !metadata.powerByStar.empty()
        && std::ranges::all_of(metadata.powerByStar, [&](const auto& power) {
            return power.power == metadata.powerByStar.front().power;
        });
    if (compact && constantPower)
    {
        dto.power = metadata.powerByStar.front().power;
    }
    else
    {
        dto.power_by_star.emplace();
        for (const auto& power : metadata.powerByStar)
        {
            dto.power_by_star->push_back({power.star, power.power});
        }
    }
    dto.mp_cost = metadata.mpCost;
    dto.shape = metadata.shape;
    dto.select_distance = metadata.selectDistance;
    dto.attack_reach_pixels = metadata.attackReachPixels;
    if (!compact)
    {
        dto.geometry = metadata.geometry;
    }
    if (!metadata.effects.sections.empty())
    {
        dto.effects = effectDescriptionDto(metadata.effects);
    }
    if (!compact && !metadata.effectNote.empty())
    {
        dto.effect_note = metadata.effectNote;
    }
    return dto;
}

RoleDto roleDto(
    const ChessGameContent& content,
    int roleId,
    CatalogDetail detail)
{
    const auto metadata = chessRoleMetadata(
        content,
        roleId,
        detail == CatalogDetail::Compact
            ? EffectDescriptionStyle::Compact
            : EffectDescriptionStyle::Full);
    RoleDto dto;
    dto.role_id = metadata.roleId;
    dto.name = metadata.name;
    dto.cost = metadata.cost;
    dto.base_stats = roleStatsDto(metadata.baseStats);
    for (const auto& ability : metadata.abilities)
    {
        dto.abilities.push_back(abilityDto(ability, detail));
    }
    dto.combos = metadata.combos;
    return dto;
}

std::optional<RoleDto> inspectRoleDto(
    const ChessGameSession& session,
    int roleId,
    CatalogDetail detail)
{
    if (!session.content().role(roleId))
    {
        return std::nullopt;
    }
    return roleDto(session.content(), roleId, detail);
}

EquipmentInfoDto equipmentInfoDtoFromMetadata(const ChessEquipmentMetadata& metadata)
{
    EquipmentInfoDto dto;
    dto.item_id = metadata.itemId;
    dto.name = metadata.name;
    dto.tier = metadata.tier;
    dto.type = chessEquipmentTypeName(metadata.equipType);
    if (!metadata.specialEffects.sections.empty())
    {
        dto.special_effects = effectDescriptionDto(metadata.specialEffects);
    }
    if (!metadata.countsAsCombos.empty())
    {
        dto.counts_as_combos = metadata.countsAsCombos;
    }
    if (!metadata.characterBonuses.empty())
    {
        dto.character_bonuses.emplace();
        for (const auto& metadataBonus : metadata.characterBonuses)
        {
            EquipmentInfoDto::CharacterBonus bonus;
            bonus.roles = metadataBonus.roles;
            if (!metadataBonus.effects.sections.empty())
            {
                bonus.effects = effectDescriptionDto(metadataBonus.effects);
            }
            if (!metadataBonus.countsAsCombos.empty())
            {
                bonus.counts_as_combos = metadataBonus.countsAsCombos;
            }
            dto.character_bonuses->push_back(std::move(bonus));
        }
    }
    return dto;
}

EquipmentInfoDto equipmentInfoDto(
    const ChessGameContent& content,
    int itemId,
    EquipmentProjection projection,
    EffectDescriptionStyle descriptionStyle)
{
    if (projection == EquipmentProjection::Detailed)
    {
        return equipmentInfoDtoFromMetadata(chessEquipmentMetadata(
            content,
            itemId,
            descriptionStyle));
    }

    const auto definition = std::ranges::find(
        content.equipment(), itemId, &EquipmentDef::itemId);
    assert(definition != content.equipment().end());
    const auto* item = content.item(itemId);
    assert(item);
    EquipmentInfoDto dto;
    dto.item_id = itemId;
    dto.name = item->name;
    dto.tier = definition->tier;
    dto.type = chessEquipmentTypeName(definition->equipType);
    return dto;
}

ComboThresholdDto comboThresholdDto(const ChessComboThresholdMetadata& threshold)
{
    return {
        threshold.requiredCount,
        threshold.name,
        effectDescriptionDto(threshold.effects),
        threshold.active,
    };
}

ComboContributionDto comboContributionDto(
    const ChessComboContributionMetadata& contribution)
{
    ComboContributionDto dto;
    dto.role_id = contribution.roleId;
    dto.role_name = contribution.roleName;
    dto.unit_ids = contribution.unitIds;
    dto.counted_star = contribution.countedStar;
    dto.physical_points = contribution.physicalPoints;
    dto.star_bonus_points = contribution.starBonusPoints;
    dto.effective_points = contribution.effectivePoints;
    dto.natural_member = contribution.naturalMember;
    for (const auto& equipment : contribution.equipmentSources)
    {
        dto.equipment_sources.push_back({equipment.id, equipment.name});
    }
    dto.explanation = contribution.explanation;
    return dto;
}

ComboDto comboDto(const ChessComboMetadata& metadata, bool full)
{
    ComboDto dto;
    dto.name = metadata.name;
    dto.physical_count = metadata.physicalCount;
    dto.effective_count = metadata.effectiveCount;
    for (const auto& threshold : metadata.thresholds)
    {
        if (threshold.active)
        {
            dto.active_threshold = threshold.requiredCount;
        }
        else if (!dto.next_required_count)
        {
            dto.next_required_count = threshold.requiredCount;
            dto.count_to_next_threshold = threshold.requiredCount - metadata.effectiveCount;
        }
    }
    if (full)
    {
        dto.count_explanation = metadata.countExplanation;
        dto.members.emplace();
        dto.thresholds.emplace();
        dto.contributions.emplace();
    }
    if (full)
    {
        for (const auto& contribution : metadata.contributions)
        {
            dto.contributions->push_back(comboContributionDto(contribution));
        }
        *dto.members = metadata.members;
    }
    if (!full)
    {
        return dto;
    }
    for (const auto& threshold : metadata.thresholds)
    {
        dto.thresholds->push_back(comboThresholdDto(threshold));
    }
    return dto;
}

ComboDto comboSummaryDto(const ChessComboMetadata& metadata)
{
    ComboDto dto;
    dto.name = metadata.name;
    dto.physical_count = metadata.physicalCount;
    dto.effective_count = metadata.effectiveCount;
    dto.active_thresholds.emplace();
    for (const auto& threshold : metadata.thresholds)
    {
        if (threshold.active)
        {
            dto.active_thresholds->push_back(comboThresholdDto(threshold));
        }
        else if (!dto.next_threshold)
        {
            dto.next_threshold = ComboDto::NextThreshold{
                threshold.requiredCount,
                threshold.name,
                effectDescriptionDto(threshold.effects),
                std::max(0, threshold.requiredCount - metadata.effectiveCount),
            };
        }
    }
    if (!metadata.contributions.empty())
    {
        dto.contribution_sources.emplace();
        for (const auto& contribution : metadata.contributions)
        {
            ComboDto::ContributionSource source;
            source.role_id = contribution.roleId;
            source.role_name = contribution.roleName;
            source.effective_points = contribution.effectivePoints;
            source.natural_member = contribution.naturalMember;
            for (const auto& equipment : contribution.equipmentSources)
            {
                source.equipment_sources.push_back({equipment.id, equipment.name});
            }
            dto.contribution_sources->push_back(std::move(source));
        }
    }
    return dto;
}

ComboDto comboDto(
    const ChessGameContent& content,
    const ComboDef& definition,
    int physicalCount,
    int effectiveCount,
    int activeThresholdIndex,
    bool full,
    const std::vector<ResolvedChessComboContribution>* contributions,
    std::span<const int> requiredCounts)
{
    return comboDto(chessComboMetadata(
        content,
        definition,
        physicalCount,
        effectiveCount,
        activeThresholdIndex,
        -1,
        contributions ? *contributions : std::vector<ResolvedChessComboContribution>{},
        full ? EffectDescriptionStyle::Full : EffectDescriptionStyle::Compact,
        requiredCounts),
        full);
}

std::optional<ComboDto> inspectComboDto(
    const ChessGameSession& session,
    std::string_view comboName,
    ComboInspectionDetail detail)
{
    const auto definition = std::ranges::find(
        session.content().combos(),
        comboName,
        &ComboDef::name);
    if (definition == session.content().combos().end() || definition->isNpcOnly)
    {
        return std::nullopt;
    }
    const auto observation = session.observe();
    const auto progress = std::ranges::find(
        observation.combos,
        definition->id,
        &ChessObservedCombo::comboId);
    assert(progress != observation.combos.end());
    const auto metadata = chessComboMetadata(
        session.content(),
        *definition,
        progress->physicalCount,
        progress->effectiveCount,
        progress->activeThresholdIndex,
        progress->nextThresholdIndex,
        progress->contributions,
        detail == ComboInspectionDetail::Full
            ? EffectDescriptionStyle::Full
            : EffectDescriptionStyle::Compact,
        progress->requiredCounts);
    return detail == ComboInspectionDetail::Full
        ? comboDto(metadata, true)
        : comboSummaryDto(metadata);
}

PreparedBattleDto preparedBattleDto(
    const ChessGameContent& content,
    const PreparedChessBattle& battle,
    PreparedBattleDetail detail,
    int maximumFrames)
{
    const bool observationCompact = detail == PreparedBattleDetail::ObservationCompact;
    const bool compact = detail == PreparedBattleDetail::Compact;
    const bool full = detail == PreparedBattleDetail::Full;
    const auto analysis = compact || full
        ? analyzePreparedChessBattle(
            battle,
            content,
            maximumFrames,
            full
                ? std::optional{ EffectDescriptionStyle::Full }
                : std::nullopt)
        : projectPreparedChessBattle(battle, content);
    PreparedBattleDto prepared;
    if (observationCompact || full)
    {
        prepared.battle_id = analysis.identity.stableBattleId;
        prepared.metadata_scope = full ? "complete" : "omitted_compact";
        prepared.chosen_map_id = analysis.identity.chosenMapId;
        prepared.coordinate_system = "x 向右增加，y 向下增加；A 表示我方、E 表示敵方、# 是障礙、~ 是水域、. 是可通行地面";
        prepared.map_candidates.emplace();
        for (const auto& map : analysis.identity.mapCandidates)
        {
            prepared.map_candidates->push_back({map.mapId, map.name});
        }
        prepared.battle_seed = analysis.identity.battleSeed;
    }
    if (full)
    {
        prepared.board.emplace();
    }
    if (analysis.identity.chosenMapId >= 0)
    {
        prepared.chosen_map_name = analysis.identity.chosenMapName;
        if (full)
        {
            prepared.board = ChessAsciiBoard::render(battle, content);
        }
    }
    if (compact || full)
    {
        prepared.ally_synergies.emplace();
        prepared.enemy_synergies.emplace();
        for (const auto& synergy : analysis.allySynergies)
        {
            prepared.ally_synergies->push_back(comboDto(synergy, full));
        }
        for (const auto& synergy : analysis.enemySynergies)
        {
            prepared.enemy_synergies->push_back(comboDto(synergy, full));
        }
    }
    for (const auto& unit : analysis.units)
    {
        PreparedUnitDto unitDto;
        unitDto.unit_id = unit.unitId;
        unitDto.name = unit.name;
        unitDto.team = chessBattleTeamName(unit.team);
        unitDto.star = unit.star;
        unitDto.cost = unit.tier;
        unitDto.x = unit.x;
        unitDto.y = unit.y;
        if (observationCompact || full)
        {
            unitDto.chess_instance_id = unit.chessInstanceId;
            unitDto.role_id = unit.roleId;
        }
        if (observationCompact || full || (compact && unit.weaponItemId >= 0))
        {
            unitDto.weapon = unit.weaponName;
        }
        if (observationCompact || full || (compact && unit.armorItemId >= 0))
        {
            unitDto.armor = unit.armorName;
        }
        if (full)
        {
            unitDto.preview_stats = roleStatsDto(unit.baselineStats);
            unitDto.stats_note = analysis.baselineStatsNote;
            unitDto.abilities.emplace();
            for (const auto& ability : unit.abilities)
            {
                unitDto.abilities->push_back(abilityDto(ability));
            }
        }
        prepared.units.push_back(std::move(unitDto));
    }
    return prepared;
}

std::optional<PreparedBattleDto> inspectPreparedBattleDto(
    const ChessGameSession& session,
    PreparedBattleDetail detail)
{
    const auto observation = session.observe();
    if (!observation.preparedBattle)
    {
        return std::nullopt;
    }
    return preparedBattleDto(
        session.content(),
        *observation.preparedBattle,
        detail,
        session.state().options.battleFrameLimit);
}

std::string rewardKindId(ChessRewardKind kind)
{
    switch (kind)
    {
    case ChessRewardKind::Equipment: return "裝備";
    case ChessRewardKind::InternalSkill: return "內功";
    case ChessRewardKind::ChallengeReward: return "遠征獎勵";
    case ChessRewardKind::Piece: return "棋子";
    case ChessRewardKind::StarUpgrade: return "升星";
    case ChessRewardKind::ForcedBan: return "禁棋";
    case ChessRewardKind::Synergy: return "羈絆";
    case ChessRewardKind::BackboneConversion: return "中堅轉換";
    }
    std::unreachable();
}

RewardOptionDto rewardOptionDto(
    const ChessGameContent& content,
    const ChessPendingReward& pending,
    const ChessRewardOption& option,
    int backboneConvertedRoleId,
    int starUpgradeRoleId = -1,
    EffectDescriptionStyle descriptionStyle = EffectDescriptionStyle::Full)
{
    RewardOptionDto dto;
    dto.id = option.id;
    dto.kind = rewardKindId(option.kind);
    dto.gold_cost = option.goldCost;
    if (option.kind == ChessRewardKind::Equipment)
    {
        const auto equipmentMetadata = chessEquipmentMetadata(
            content, option.value, descriptionStyle);
        dto.equipment = equipmentInfoDtoFromMetadata(equipmentMetadata);
        dto.label = dto.equipment->name;
        dto.description = std::format("{}階{}", dto.equipment->tier, dto.equipment->type);
        const auto appendDescriptionLine = [&](std::string line)
        {
            dto.description += "\n";
            dto.description += std::move(line);
        };
        for (const auto& effect : effectDescriptionTextRows(
            equipmentMetadata.specialEffects))
        {
            appendDescriptionLine("特殊：" + effect);
        }
        for (const auto& comboName : equipmentMetadata.countsAsCombos)
        {
            appendDescriptionLine("計作" + comboName);
        }
        for (const auto& bonus : equipmentMetadata.characterBonuses)
        {
            std::string heading = "角色加成(";
            for (std::size_t index = 0; index < bonus.roles.size(); ++index)
            {
                if (index > 0) heading += "、";
                heading += bonus.roles[index];
            }
            heading += ")：";
            appendDescriptionLine(std::move(heading));
            for (const auto& effect : effectDescriptionTextRows(bonus.effects))
            {
                appendDescriptionLine("  " + effect);
            }
            for (const auto& comboName : bonus.countsAsCombos)
            {
                appendDescriptionLine("  計作" + comboName);
            }
        }
    }
    else if (option.kind == ChessRewardKind::InternalSkill)
    {
        const auto found = std::ranges::find(content.neigong(), option.value, &NeigongDef::magicId);
        assert(found != content.neigong().end());
        dto.label = found->name;
        dto.description = std::format("{}階", found->tier);
        const auto rendered = describeGameplayEffects(found->effects, descriptionStyle);
        const auto effectText = joinEffectDescriptionRows(rendered);
        if (!effectText.empty())
        {
            dto.description += "\n";
            dto.description += effectText;
        }
    }
    else if (option.kind == ChessRewardKind::Piece || option.kind == ChessRewardKind::ForcedBan)
    {
        const auto* role = content.role(option.value);
        assert(role);
        dto.role_id = option.value;
        dto.label = role->Name;
        dto.cost = content.effectiveTier(option.value, backboneConvertedRoleId);
        dto.printed_cost = role->Cost;
        dto.description = std::format("{}費棋子", *dto.cost);
    }
    else if (option.kind == ChessRewardKind::StarUpgrade)
    {
        assert(starUpgradeRoleId >= 0);
        const auto* role = content.role(starUpgradeRoleId);
        assert(role);
        dto.chess_instance_id = option.value;
        dto.role_id = starUpgradeRoleId;
        dto.cost = content.effectiveTier(starUpgradeRoleId, backboneConvertedRoleId);
        dto.printed_cost = role->Cost;
        dto.label = role->Name;
        dto.description = std::format("升至 {}★", option.value2);
    }
    else if (option.kind == ChessRewardKind::Synergy)
    {
        const auto combo = std::ranges::find(content.combos(), option.value, &ComboDef::id);
        assert(combo != content.combos().end());
        dto.label = combo->name;
        dto.description = std::format("永久增加{}羈絆人數", content.balance().talent(ChessTalentId::Alliance).selectedComboBonus);
    }
    else if (option.kind == ChessRewardKind::BackboneConversion)
    {
        if (option.value < 0)
        {
            dto.label = "維持原棋池";
            dto.description = "確認後開啟商店";
        }
        else
        {
            const auto* role = content.role(option.value);
            assert(role);
            dto.role_id = option.value;
            dto.label = role->Name;
            dto.cost = option.value2;
            dto.printed_cost = role->Cost;
            dto.description = std::format("{} → {}費；本局永久生效", role->Cost, option.value2);
        }
    }
    else
    {
        assert(pending.kind == ChessRewardKind::ChallengeReward);
        dto.label = option.id;
        dto.description = option.id;
    }
    if (option.goldCost > 0)
    {
        dto.description += std::format("；選擇需支付 {} 金幣", option.goldCost);
    }
    return dto;
}

std::set<int> observationRelevantRoleIds(const ChessGameplayObservation& observation)
{
    std::set<int> result;
    for (const auto& slot : observation.shop)
    {
        if (slot.roleId >= 0) result.insert(slot.roleId);
    }
    for (const auto& piece : observation.roster)
    {
        result.insert(piece.roleId);
    }
    if (observation.preparedBattle)
    {
        for (const auto& unit : observation.preparedBattle->units)
        {
            result.insert(unit.roleId);
        }
    }
    if (observation.pendingReward)
    {
        for (const auto& option : observation.pendingReward->options)
        {
            if (option.kind == ChessRewardKind::Piece || option.kind == ChessRewardKind::ForcedBan
                || (option.kind == ChessRewardKind::BackboneConversion && option.value >= 0))
            {
                result.insert(option.value);
            }
            else if (option.kind == ChessRewardKind::StarUpgrade)
            {
                const auto piece = std::ranges::find(
                    observation.roster,
                    option.value,
                    &ChessSessionPiece::instanceId);
                assert(piece != observation.roster.end());
                result.insert(piece->roleId);
            }
        }
    }
    return result;
}

ObservationDto observationDto(
    const ChessGameplayObservation& observation,
    const ChessGameContent& content,
    ObservationDetail detail,
    std::string roleMetadataScope,
    std::span<const ChessLegalActionDescriptor> legalActions)
{
    ObservationDto dto{};
    dto.talent = chessTalentId(observation.talent);
    dto.talent_name = observation.talentName;
    if (observation.selectedTalentComboId >= 0)
    {
        const auto combo = std::ranges::find(content.combos(), observation.selectedTalentComboId, &ComboDef::id);
        assert(combo != content.combos().end());
        dto.talent_synergy = NamedIdDto{combo->id, combo->name};
    }
    dto.content_fingerprint = chessSha256Hex(content.contentFingerprint());
    dto.talent_has_legendary_shop = observation.talentHasLegendaryShop;
    dto.legendary_shop_unlocked = observation.talentHasLegendaryShop
        && content.balance().legendaryShop.unlockFight > 0
        && observation.fight >= content.balance().legendaryShop.unlockFight;
    dto.shop_guarantees = observation.shopGuarantees;
    if (observation.backboneConvertedRoleId >= 0)
    {
        const int id = observation.backboneConvertedRoleId;
        const auto* role = content.role(id);
        dto.backbone_conversion = RoleTierDto{id, role->Name, content.effectiveTier(id, id), role->Cost};
    }
    dto.late_bloomer_selection_used = observation.lateBloomerSelectionUsed;
    dto.evolution_wins = observation.evolutionWins;
    dto.remaining_victory_battles = observation.remainingVictoryBattles;
    dto.late_bloomer_reminder = observation.lateBloomerReminder;
    dto.next_basic_equipment_reward = observation.nextBasicEquipmentReward;
    dto.next_talent_equipment_reward = observation.nextTalentEquipmentReward;
    const bool full = detail == ObservationDetail::Full;
    if (full)
    {
        dto.talent_description = observation.talentDescription;
    }
    dto.detail = full ? "full" : "compact";
    dto.phase = phaseText(observation.phase);
    dto.money = observation.money;
    dto.total_campaign_rounds = content.balance().totalFights;
    dto.experience = observation.experience;
    dto.experience_for_next_level = observation.experienceForNextLevel;
    dto.level = observation.level;
    dto.maximum_deployment = observation.maximumDeployment;
    dto.base_deployment = observation.baseDeployment;
    dto.deployment_bonus = observation.deploymentBonus;
    dto.deployed_count = observation.deployedCount;
    dto.deployment_overflow = observation.deploymentOverflow;
    dto.deployment_bonus_sources = observation.deploymentBonusSources;
    dto.deployment_readiness_reason = observation.deploymentReadinessReason;
    dto.fight = observation.fight;
    dto.campaign_complete = observation.campaignComplete;
    dto.interest_gold = observation.interestGold;
    dto.next_interest_threshold = observation.nextInterestThreshold;
    dto.maximum_interest_gold = observation.maximumInterestGold;
    dto.projected_victory_income = observation.projectedVictoryIncome;
    dto.projected_victory_income_excludes_conditional_bonuses = true;
    dto.current_ban_count = static_cast<int>(observation.bans.size());
    dto.maximum_ban_count = observation.maximumBanCount;
    dto.remaining_ban_capacity = std::max(0, observation.maximumBanCount - static_cast<int>(observation.bans.size()));
    dto.shop_locked = observation.shopLocked;
    dto.free_shop_refresh_available = observation.freeShopRefreshAvailable;
    if (full)
    {
        dto.difficulty = observation.difficulty == Difficulty::Easy
            ? "easy"
            : observation.difficulty == Difficulty::Normal ? "normal" : "hard";
        dto.position_swap_enabled = observation.options.positionSwapEnabled;
        dto.boss_interval = content.balance().bossInterval;
        dto.forced_bans_enabled = !content.balance().banUnlocks.empty();
        dto.projected_base_victory_gold = observation.projectedBaseVictoryGold;
        dto.ban_effect_timing = "禁棋只影響之後生成或刷新的商店；目前商店既有棋子不會被移除，仍可購買";
        dto.free_shop_refresh_granted_fight = observation.freeShopRefreshGrantedFight;
    }
    for (int index = 0; index < static_cast<int>(observation.shop.size()); ++index)
    {
        const auto& slot = observation.shop[index];
        if (slot.roleId < 0)
        {
            dto.shop.push_back({index});
            continue;
        }
        const auto* role = content.role(slot.roleId);
        assert(role);
        dto.shop.push_back({index, slot.roleId, role->Name, slot.tier});
    }
    for (const auto& piece : observation.roster)
    {
        dto.roster.push_back(ProtocolDetail::pieceDto(content, observation, piece, full));
    }
    dto.formation_slots = observation.formationSlots;
    for (const auto& equipment : observation.equipmentInventory)
    {
        dto.equipment_inventory.push_back({
            equipment.instanceId,
            equipmentInfoDto(
                content,
                equipment.itemId,
                full ? EquipmentProjection::Detailed : EquipmentProjection::Identity),
            equipment.assignedChessInstanceId,
        });
    }
    if (full)
    {
        dto.bans.emplace();
        for (const int roleId : observation.bans)
        {
            const auto* role = content.role(roleId);
            assert(role);
            dto.bans->push_back({roleId, role->Name,
                content.effectiveTier(roleId, observation.backboneConvertedRoleId), role->Cost});
        }
        dto.obtained_internal_skills.emplace();
        for (const int magicId : observation.obtainedNeigongIds)
        {
            const auto found = std::ranges::find(content.neigong(), magicId, &NeigongDef::magicId);
            assert(found != content.neigong().end());
            dto.obtained_internal_skills->push_back({magicId, found->name});
        }
    }
    dto.completed_challenges = observation.completedChallengeNames;
    for (const auto& combo : observation.combos)
    {
        if (combo.effectiveCount == 0)
        {
            continue;
        }
        const auto found = std::ranges::find(content.combos(), combo.comboId, &ComboDef::id);
        assert(found != content.combos().end());
        dto.combos.push_back(ProtocolDetail::comboDto(
            content,
            *found,
            combo.physicalCount,
            combo.effectiveCount,
            combo.activeThresholdIndex,
            full,
            &combo.contributions,
            combo.requiredCounts));
    }
    if (observation.preparedBattle)
    {
        dto.prepared_battle = preparedBattleDto(
            content,
            *observation.preparedBattle,
            full ? PreparedBattleDetail::Full : PreparedBattleDetail::ObservationCompact,
            observation.options.battleFrameLimit);
    }
    if (observation.pendingReward)
    {
        PendingRewardDto pending;
        pending.id = observation.pendingReward->id;
        pending.kind = rewardKindId(observation.pendingReward->kind);
        const auto optionAvailable = [&](const ChessRewardOption& option) {
            return option.goldCost <= observation.money
                && (observation.pendingReward->kind != ChessRewardKind::ForcedBan
                    || !std::ranges::contains(observation.bans, option.value));
        };
        pending.option_count = static_cast<int>(std::ranges::count_if(
            observation.pendingReward->options,
            optionAvailable));
        pending.additional_option_cost = observation.pendingReward->additionalOptionCost;
        pending.eligible_tiers = observation.pendingReward->eligibleTiers;
        if (observation.pendingReward->kind == ChessRewardKind::BackboneConversion)
            pending.decision_requirement = "開局確認一名棋子轉為三費，或選擇維持原棋池，然後開啟商店";
        if (observation.pendingReward->kind == ChessRewardKind::ForcedBan)
        {
            pending.option_count_description = "目前仍可選的禁棋候選角色數量，不是剩餘選擇次數";
            pending.maximum_selections = observation.pendingReward->choiceCount;
            pending.remaining_selections = observation.pendingReward->parameter;
            pending.current_ban_count = static_cast<int>(observation.bans.size());
            pending.maximum_total_bans = observation.maximumBanCount;
            pending.selection_optional = true;
            pending.decision_requirement = "此階段強制先完成禁棋決策：可禁用至多剩餘次數，也可直接放棄；放棄的次數不會保留";
        }
        if (observation.pendingReward->kind == ChessRewardKind::Equipment)
        {
            std::map<std::string, int> groups;
            for (const auto& option : observation.pendingReward->options)
            {
                if (!optionAvailable(option))
                {
                    continue;
                }
                const auto definition = std::ranges::find(
                    content.equipment(), option.value, &EquipmentDef::itemId);
                assert(definition != content.equipment().end());
                ++groups[std::format(
                    "{}階{}",
                    definition->tier,
                    chessEquipmentTypeName(definition->equipType))];
            }
            for (const auto& [label, count] : groups)
            {
                pending.option_groups.push_back({label, count});
            }
        }
        const bool largeEquipmentChoice = observation.pendingReward->kind == ChessRewardKind::Equipment
            && pending.option_count > 12;
        if (full
            || (observation.pendingReward->kind != ChessRewardKind::ForcedBan
                && !largeEquipmentChoice))
        {
            pending.options.emplace();
            for (const auto& option : observation.pendingReward->options)
            {
                if (!optionAvailable(option))
                {
                    continue;
                }
                int starUpgradeRoleId = -1;
                if (option.kind == ChessRewardKind::StarUpgrade)
                {
                    const auto piece = std::ranges::find(
                        observation.roster,
                        option.value,
                        &ChessSessionPiece::instanceId);
                    assert(piece != observation.roster.end());
                    starUpgradeRoleId = piece->roleId;
                }
                pending.options->push_back(rewardOptionDto(
                    content,
                    *observation.pendingReward,
                    option,
                    observation.backboneConvertedRoleId,
                    starUpgradeRoleId,
                    full
                        ? EffectDescriptionStyle::Full
                        : EffectDescriptionStyle::Compact));
            }
        }
        dto.pending_reward = std::move(pending);
    }
    if (full)
    {
        dto.role_metadata_scope = !roleMetadataScope.empty()
            ? std::move(roleMetadataScope)
            : "complete";
        dto.equipment_metadata_scope = "complete";
        dto.relevant_roles.emplace();
        for (const int roleId : observationRelevantRoleIds(observation))
        {
            dto.relevant_roles->push_back(roleDto(content, roleId));
        }
    }
    if (full || observation.lastBattleOutcome != Battle::BattleOutcome::InProgress)
    {
        dto.last_battle_outcome = battleOutcomeId(observation.lastBattleOutcome);
        dto.last_battle_outcome_description = chessBattleOutcomeDescription(observation.lastBattleOutcome);
        dto.last_battle_end_frame = observation.lastBattleEndFrame;
    }
    if (full)
    {
        dto.last_battle_digest = chessSha256Hex(observation.lastBattleDigest);
    }
    for (const auto& legal : legalActions)
    {
        dto.legal_action_types.push_back(chessActionTypeId(legal.type));
    }
    dto.state_hash = chessSha256Hex(observation.stateHash);
    return dto;
}

std::string ruleErrorId(ChessRuleErrorCode error)
{
    switch (error)
    {
    case ChessRuleErrorCode::None: return "none";
    case ChessRuleErrorCode::WrongPhase: return "wrong_phase";
    case ChessRuleErrorCode::TransitionPending: return "transition_pending";
    case ChessRuleErrorCode::UnsupportedAction: return "unsupported_action";
    case ChessRuleErrorCode::InvalidShopSlot: return "invalid_shop_slot";
    case ChessRuleErrorCode::EmptyShopSlot: return "empty_shop_slot";
    case ChessRuleErrorCode::InsufficientGold: return "insufficient_gold";
    case ChessRuleErrorCode::BenchFull: return "bench_full";
    case ChessRuleErrorCode::UnknownChessInstance: return "unknown_chess_instance";
    case ChessRuleErrorCode::DuplicateIdentifier: return "duplicate_identifier";
    case ChessRuleErrorCode::DeploymentLimitExceeded: return "deployment_limit_exceeded";
    case ChessRuleErrorCode::MaximumLevel: return "maximum_level";
    case ChessRuleErrorCode::InvalidRole: return "invalid_role";
    case ChessRuleErrorCode::BanLimitReached: return "ban_limit_reached";
    case ChessRuleErrorCode::RoleNotSeen: return "role_not_seen";
    case ChessRuleErrorCode::RoleAlreadyBanned: return "role_already_banned";
    case ChessRuleErrorCode::DeploymentRequired: return "deployment_required";
    case ChessRuleErrorCode::InvalidMap: return "invalid_map";
    case ChessRuleErrorCode::InvalidSwap: return "invalid_swap";
    case ChessRuleErrorCode::UnknownEquipmentInstance: return "unknown_equipment_instance";
    case ChessRuleErrorCode::InvalidEquipment: return "invalid_equipment";
    case ChessRuleErrorCode::EquipmentTypeMismatch: return "equipment_type_mismatch";
    case ChessRuleErrorCode::LegendaryShopLocked: return "legendary_shop_locked";
    case ChessRuleErrorCode::InvalidReward: return "invalid_reward";
    case ChessRuleErrorCode::UnknownChallenge: return "unknown_challenge";
    case ChessRuleErrorCode::ChallengeAlreadyPending: return "challenge_already_pending";
    case ChessRuleErrorCode::CampaignAlreadyComplete: return "campaign_already_complete";
    case ChessRuleErrorCode::CampaignNotComplete: return "campaign_not_complete";
    case ChessRuleErrorCode::NoPreparedBattle: return "no_prepared_battle";
    case ChessRuleErrorCode::InvalidFormation: return "invalid_formation";
    case ChessRuleErrorCode::TalentSelectionUnavailable: return "talent_selection_unavailable";
    }
    std::unreachable();
}

std::string challengeDescription(
    const ChessGameContent& content,
    const BalanceConfig::ChallengeDef& challenge)
{
    return chessChallengeMetadata(content, challenge).summaryDescription;
}

ChallengeDto challengeDto(
    const ChessGameContent& content,
    const BalanceConfig::ChallengeDef& challenge)
{
    const auto metadata = chessChallengeMetadata(content, challenge);
    ChallengeDto dto;
    dto.name = metadata.name;
    dto.description = metadata.description;
    dto.enemy_count = static_cast<int>(metadata.enemies.size());
    for (const auto& enemy : metadata.enemies)
    {
        ChallengeEnemyDto enemyDto;
        enemyDto.role_id = enemy.roleId;
        enemyDto.name = enemy.name;
        enemyDto.star = enemy.star;
        if (enemy.weapon)
        {
            enemyDto.weapon = equipmentInfoDto(content, enemy.weapon->itemId);
        }
        if (enemy.armor)
        {
            enemyDto.armor = equipmentInfoDto(content, enemy.armor->itemId);
        }
        dto.enemies.push_back(std::move(enemyDto));
    }
    for (const auto& reward : metadata.rewards)
    {
        dto.rewards.push_back({reward});
    }
    return dto;
}

std::optional<EquipmentInfoDto> inspectEquipmentDto(
    const ChessGameSession& session,
    int itemId)
{
    const auto definition = std::ranges::find(
        session.content().equipment(),
        itemId,
        &EquipmentDef::itemId);
    if (definition == session.content().equipment().end())
    {
        return std::nullopt;
    }
    return equipmentInfoDto(session.content(), itemId, EquipmentProjection::Detailed);
}

std::optional<ChallengeDto> inspectChallengeDto(
    const ChessGameSession& session,
    std::string_view challengeName)
{
    const auto definition = std::ranges::find(
        session.content().balance().challenges,
        challengeName,
        &BalanceConfig::ChallengeDef::name);
    if (definition == session.content().balance().challenges.end())
    {
        return std::nullopt;
    }
    return challengeDto(session.content(), *definition);
}

std::string legalActionExampleJson(
    const ChessGameSession& session,
    const ChessLegalActionDescriptor& descriptor)
{
    ChessAction action;
    action.type = descriptor.type;
    switch (descriptor.type)
    {
    case ChessActionType::BuyShopSlot:
        action.shopSlot = descriptor.candidateIds.front();
        break;
    case ChessActionType::SetShopLocked:
    case ChessActionType::SetPositionSwapEnabled:
        action.value = true;
        break;
    case ChessActionType::SellChess:
    case ChessActionType::ChooseLateBloomer:
        action.chessInstanceId = descriptor.candidateIds.front();
        break;
    case ChessActionType::SetDeployment:
        for (const auto& [id, piece] : session.state().roster)
            if (piece.deployed) action.chessInstanceIds.push_back(id);
        break;
    case ChessActionType::SetFormation:
        action.chessInstanceIds = session.state().formationSlots;
        break;
    case ChessActionType::AddBan:
        action.roleId = descriptor.candidateIds.front();
        break;
    case ChessActionType::Equip:
    {
        action.equipmentInstanceId = descriptor.candidateIds.front();
        const auto& equipment = session.state().equipmentInventory.at(action.equipmentInstanceId);
        const auto alternateTarget = std::ranges::find_if(
            session.state().roster,
            [&](const auto& entry) {
                return entry.first != equipment.assignedChessInstanceId;
            });
        action.targetChessInstanceId = alternateTarget != session.state().roster.end()
            ? alternateTarget->first
            : session.state().roster.begin()->first;
        break;
    }
    case ChessActionType::BuyLegendaryEquipment:
        action.itemId = descriptor.candidateIds.front();
        break;
    case ChessActionType::ChooseMap:
        action.mapId = descriptor.candidateIds.front();
        break;
    case ChessActionType::SwapPositions:
        if (descriptor.candidateIds.size() >= 2)
        {
            action.chessInstanceId = descriptor.candidateIds[0];
            action.targetChessInstanceId = descriptor.candidateIds[1];
        }
        else
        {
            return chessActionPayloadSchema(descriptor.type);
        }
        break;
    case ChessActionType::ChooseReward:
        action.rewardId = descriptor.candidateStableIds.front();
        break;
    case ChessActionType::StartChallenge:
        action.challengeName = descriptor.candidateStableIds.front();
        break;
    default:
        break;
    }
    return serializeChessActionJson(action);
}

LegalActionDto legalActionDto(
    const ChessGameSession& session,
    const ChessLegalActionDescriptor& descriptor)
{
    LegalActionDto dto;
    dto.type = chessActionTypeId(descriptor.type);
    dto.description = chessActionDescription(descriptor.type);
    dto.action_schema = glz::raw_json(chessActionPayloadSchema(descriptor.type));
    dto.example = glz::raw_json(legalActionExampleJson(session, descriptor));
    dto.minimum_selection = descriptor.minimumSelection;
    dto.maximum_selection = descriptor.maximumSelection;
    const auto& content = session.content();
    const auto& state = session.state();
    const auto economicPreview = [&]() -> std::optional<LegalActionDto::EconomicPreview> {
        LegalActionDto::EconomicPreview preview;
        preview.current_gold = state.money;
        switch (descriptor.type)
        {
        case ChessActionType::RefreshShop:
            preview.gold_cost = state.freeShopRefreshAvailable ? 0 : content.balance().refreshCost;
            preview.projected_gold_after = state.money - preview.gold_cost;
            preview.affected_option_count = static_cast<int>(state.shop.size());
            preview.consumes_free_shop_refresh = state.freeShopRefreshAvailable;
            preview.result = std::format(
                "重新生成全部 {} 個商店欄位並解除商店鎖定",
                state.shop.size());
            return preview;
        case ChessActionType::BuyExp:
        {
            auto projected = state;
            ChessManagementRules::gainExperience(
                projected,
                content,
                content.balance().buyExpAmount);
            preview.gold_cost = content.balance().buyExpCost;
            preview.projected_gold_after = state.money - preview.gold_cost;
            preview.experience_gained = content.balance().buyExpAmount;
            preview.projected_experience_after = projected.experience;
            preview.projected_level_after = projected.level;
            preview.result = std::format(
                "獲得 {} 經驗；購買後為等級 {}、累積經驗 {}",
                content.balance().buyExpAmount,
                projected.level,
                projected.experience);
            return preview;
        }
        case ChessActionType::RerollEnemySeed:
            preview.gold_cost = content.balance().enemyRerollCost;
            preview.projected_gold_after = state.money - preview.gold_cost;
            preview.result = "重新生成下一戰的敵方陣容、裝備、地圖與戰鬥種子";
            return preview;
        case ChessActionType::BuyLegendaryEquipment:
            preview.gold_cost = content.balance().legendaryShop.price;
            preview.projected_gold_after = state.money - preview.gold_cost;
            preview.affected_option_count = 1;
            preview.result = "取得所選的 4 階裝備實例並放入裝備庫";
            return preview;
        default:
            return std::nullopt;
        }
    }();
    dto.economic_preview = economicPreview;
    if (descriptor.type == ChessActionType::Equip)
    {
        const auto& equipment = state.equipmentInventory.at(descriptor.candidateIds.front());
        if (equipment.assignedChessInstanceId >= 0)
        {
            dto.example_note = state.roster.size() > 1
                ? "範例會把目前已裝備的項目移給另一名棋子"
                : "目前沒有未分配裝備或其他棋子；範例合法，但不會改變持有者";
        }
    }
    std::vector<LegalActionDto::Candidate> primaryCandidates;
    for (const int id : descriptor.candidateIds)
    {
        LegalActionDto::Candidate candidate;
        candidate.id = id;
        if (descriptor.type == ChessActionType::BuyShopSlot)
        {
            const auto& slot = state.shop.at(id);
            const auto* role = content.role(slot.roleId);
            assert(role);
            const int cost = ChessManagementRules::pieceValue(state, content, slot.roleId, 1);
            candidate.label = role->Name;
            candidate.description = std::format(
                "商店欄位 {}；{}費角色；價格 {} 金幣",
                id,
                slot.tier,
                cost);
            candidate.gold_cost = cost;
            candidate.projected_gold_after = state.money - cost;
        }
        else if (descriptor.type == ChessActionType::SellChess
            || descriptor.type == ChessActionType::SetDeployment
            || descriptor.type == ChessActionType::ChooseLateBloomer)
        {
            const auto& piece = state.roster.at(id);
            const auto* role = content.role(piece.roleId);
            assert(role);
            candidate.label = role->Name;
            candidate.description = std::format("棋子實例 {}；{}費；{}★{}", id,
                content.effectiveTier(piece.roleId, state.backboneConvertedRoleId), piece.star,
                piece.deployed ? "；目前出戰" : "");
            if (descriptor.type == ChessActionType::SellChess)
            {
                const int gain = ChessManagementRules::pieceValue(state, content, piece.roleId, piece.star);
                candidate.gold_gain = gain;
                candidate.projected_gold_after = state.money + gain;
                candidate.description += std::format("；出售獲得 {} 金幣", gain);
            }
        }
        else if (descriptor.type == ChessActionType::AddBan)
        {
            const auto* role = content.role(id);
            assert(role);
            candidate.label = role->Name;
            candidate.description = std::format("{}費棋子", content.effectiveTier(id, state.backboneConvertedRoleId));
        }
        else if (descriptor.type == ChessActionType::Equip)
        {
            const auto& equipment = state.equipmentInventory.at(id);
            const auto info = equipmentInfoDto(
                content,
                equipment.itemId,
                EquipmentProjection::Identity);
            candidate.label = info.name;
            candidate.assigned_chess_instance_id = equipment.assignedChessInstanceId;
            if (equipment.assignedChessInstanceId < 0)
            {
                candidate.label += "（未分配）";
                candidate.description = std::format("裝備實例 {}；{}階{}；未分配", id, info.tier, info.type);
            }
            else
            {
                const auto& owner = state.roster.at(equipment.assignedChessInstanceId);
                const auto* ownerRole = content.role(owner.roleId);
                assert(ownerRole);
                candidate.label += std::format("（{}已裝備）", ownerRole->Name);
                candidate.assigned_to = std::format(
                    "{}（棋子實例 {}）",
                    ownerRole->Name,
                    equipment.assignedChessInstanceId);
                candidate.description = std::format(
                    "裝備實例 {}；{}階{}；目前由{}（棋子實例 {}）裝備",
                    id,
                    info.tier,
                    info.type,
                    ownerRole->Name,
                    equipment.assignedChessInstanceId);
            }
        }
        else if (descriptor.type == ChessActionType::BuyLegendaryEquipment)
        {
            const auto info = equipmentInfoDto(
                content,
                id,
                EquipmentProjection::Identity);
            const int cost = content.balance().legendaryShop.price;
            candidate.label = info.name;
            candidate.description = std::format("{}階{}；價格 {} 金幣", info.tier, info.type, cost);
            candidate.gold_cost = cost;
            candidate.projected_gold_after = state.money - cost;
        }
        else if (descriptor.type == ChessActionType::ChooseMap)
        {
            candidate.label = chessBattleMapDisplayName(content, id);
        }
        else if (descriptor.type == ChessActionType::SwapPositions)
        {
            assert(state.preparedBattle);
            const auto unit = std::ranges::find(state.preparedBattle->units, id, &PreparedChessBattleUnit::unitId);
            assert(unit != state.preparedBattle->units.end());
            const auto* role = content.role(unit->roleId);
            assert(role);
            candidate.label = role->Name;
            candidate.description = std::format("戰鬥單位 {}；位置 ({},{})", id, unit->x, unit->y);
        }
        candidate.value = std::to_string(id);
        primaryCandidates.push_back(std::move(candidate));
    }
    for (const auto& value : descriptor.candidateStableIds)
    {
        LegalActionDto::Candidate candidate;
        candidate.value = value;
        candidate.label = value;
        if (descriptor.type == ChessActionType::ChooseReward)
        {
            assert(!state.pendingRewards.empty());
            const auto option = std::ranges::find(state.pendingRewards.front().options, value, &ChessRewardOption::id);
            assert(option != state.pendingRewards.front().options.end());
            const int starUpgradeRoleId = option->kind == ChessRewardKind::StarUpgrade
                ? state.roster.at(option->value).roleId
                : -1;
            const auto reward = rewardOptionDto(
                content,
                state.pendingRewards.front(),
                *option,
                state.backboneConvertedRoleId,
                starUpgradeRoleId);
            candidate.label = reward.label;
            candidate.description = reward.description;
            if (option->goldCost > 0)
            {
                candidate.gold_cost = option->goldCost;
                candidate.projected_gold_after = state.money - option->goldCost;
            }
            if (reward.equipment)
            {
                candidate.group = std::format(
                    "{}階{}",
                    reward.equipment->tier,
                    reward.equipment->type);
            }
        }
        else if (descriptor.type == ChessActionType::StartChallenge)
        {
            const auto challenge = std::ranges::find(content.balance().challenges, value, &BalanceConfig::ChallengeDef::name);
            assert(challenge != content.balance().challenges.end());
            candidate.description = challengeDescription(content, *challenge);
        }
        primaryCandidates.push_back(std::move(candidate));
    }
    const auto primaryField = [&]() -> std::string {
        switch (descriptor.type)
        {
        case ChessActionType::BuyShopSlot: return "slot";
        case ChessActionType::SellChess: return "chess_instance_id";
        case ChessActionType::ChooseLateBloomer: return "chess_instance_id";
        case ChessActionType::SetDeployment: return "chess_instance_ids";
        case ChessActionType::SetFormation: return "chess_instance_ids";
        case ChessActionType::AddBan: return "role_id";
        case ChessActionType::Equip: return "equipment_instance_id";
        case ChessActionType::BuyLegendaryEquipment: return "item_id";
        case ChessActionType::ChooseMap: return "map_id";
        case ChessActionType::SwapPositions: return "first_unit_id";
        case ChessActionType::ChooseReward: return "reward_id";
        case ChessActionType::StartChallenge: return "challenge_name";
        default: return {};
        }
    }();
    if (!primaryField.empty())
    {
        dto.candidates_by_field.push_back({
            primaryField,
            descriptor.type == ChessActionType::SetDeployment
                || descriptor.type == ChessActionType::SetFormation,
            primaryCandidates,
        });
    }
    if (descriptor.type == ChessActionType::Equip)
    {
        LegalActionDto::FieldCandidates targets;
        targets.field = "target_chess_instance_id";
        for (const auto& [instanceId, piece] : state.roster)
        {
            const auto* role = content.role(piece.roleId);
            assert(role);
            targets.candidates.push_back({
                instanceId,
                std::to_string(instanceId),
                role->Name,
                std::format("{}★{}", piece.star, piece.deployed ? "；目前出戰" : ""),
            });
        }
        dto.candidates_by_field.push_back(std::move(targets));
    }
    else if (descriptor.type == ChessActionType::SwapPositions)
    {
        dto.candidates_by_field.push_back({"second_unit_id", false, primaryCandidates});
    }
    return dto;
}

ShopOddsDto shopOddsDto(
    const ChessGameContent& content,
    const ChessShopOddsAnalysis& analysis)
{
    ShopOddsDto dto;
    dto.level = analysis.level;
    dto.total_effective_weight = analysis.totalEffectiveWeight;
    for (const auto& tier : analysis.tiers)
    {
        ShopTierOddsDto tierDto;
        tierDto.tier = tier.tier;
        tierDto.configured_weight = tier.configuredWeight;
        tierDto.probability = tier.probability;
        tierDto.available_role_count = static_cast<int>(tier.availableRoleIds.size());
        for (const int roleId : tier.availableRoleIds)
        {
            const auto* role = content.role(roleId);
            assert(role);
            tierDto.available_roles.push_back({roleId, role->Name});
        }
        dto.tiers.push_back(std::move(tierDto));
    }
    dto.pool_note = analysis.poolNote;
    return dto;
}

ShopOddsSummaryDto shopOddsSummaryDto(const ChessShopOddsAnalysis& analysis)
{
    ShopOddsSummaryDto dto;
    dto.level = analysis.level;
    for (const auto& tier : analysis.tiers)
    {
        dto.tiers.push_back({
            tier.tier,
            tier.probability,
            static_cast<int>(tier.availableRoleIds.size()),
        });
    }
    return dto;
}

std::optional<ShopOddsDto> inspectShopOddsDto(
    const ChessGameSession& session,
    std::optional<int> requestedLevel)
{
    const int level = requestedLevel.value_or(session.state().level);
    if (level < 0
        || level >= static_cast<int>(session.content().balance().shopWeights.size()))
    {
        return std::nullopt;
    }
    return shopOddsDto(
        session.content(),
        queryChessShopOdds(session.state(), session.content(), level));
}

ShopSlotInspectionDto shopSlotInspectionDto(
    const ChessGameContent& content,
    const ChessShopSlotAnalysis& analysis)
{
    ShopSlotInspectionDto dto;
    dto.slot = analysis.slot;
    dto.occupied = analysis.occupied;
    if (!analysis.occupied)
    {
        return dto;
    }
    const auto* role = content.role(analysis.roleId);
    assert(role);
    dto.role_id = analysis.roleId;
    dto.name = role->Name;
    dto.cost = analysis.cost;
    dto.shop_tier = analysis.shopTier;
    dto.owned_copies = analysis.ownedCopies;
    for (const auto& copies : analysis.copiesByStar)
    {
        dto.copies_by_star.push_back({copies.star, copies.count});
    }
    dto.purchase_legal = analysis.purchaseError == ChessRuleErrorCode::None;
    dto.purchase_error = ruleErrorId(analysis.purchaseError);
    dto.gold_cost = analysis.goldCost;
    dto.projected_gold_after = analysis.projectedGoldAfter;
    switch (analysis.projectedResult)
    {
    case ChessProjectedPurchaseResult::BenchFull:
        dto.purchase_result = "bench_full";
        break;
    case ChessProjectedPurchaseResult::AddOneStar:
        dto.purchase_result = "add_1_star";
        break;
    case ChessProjectedPurchaseResult::Merge:
        dto.purchase_result = std::format(
            "merge_to_{}_star",
            analysis.projectedResultStar);
        break;
    }
    for (const auto& synergy : analysis.synergies)
    {
        dto.synergies.push_back({
            synergy.name,
            synergy.current,
            synergy.afterPurchase,
        });
    }
    dto.level_tier_probability = analysis.levelTierProbability;
    return dto;
}

std::optional<ShopSlotInspectionDto> inspectShopSlotDto(
    const ChessGameSession& session,
    int slotIndex)
{
    if (slotIndex < 0
        || slotIndex >= static_cast<int>(session.state().shop.size()))
    {
        return std::nullopt;
    }
    return shopSlotInspectionDto(
        session.content(),
        queryChessShopSlot(
            session.state(),
            session.content(),
            slotIndex));
}

ShopInspectionDto shopInspectionDto(const ChessGameSession& session)
{
    const auto analysis = queryChessShop(
        session.state(),
        session.content());
    ShopInspectionDto dto;
    dto.money = analysis.money;
    dto.level = analysis.level;
    for (const auto& slot : analysis.slots)
    {
        dto.slots.push_back(shopSlotInspectionDto(session.content(), slot));
    }
    dto.odds = shopOddsSummaryDto(analysis.odds);
    return dto;
}

PlanDto planDto(const ChessGameSession& session, std::span<const int> roleIds)
{
    const auto& state = session.state();
    const auto& content = session.content();
    const auto& balance = content.balance();
    PlanDto dto{};
    dto.content_fingerprint = chessSha256Hex(content.contentFingerprint());
    dto.money = state.money;
    dto.bench_used = static_cast<int>(std::ranges::count_if(state.roster,
        [](const auto& entry) { return !entry.second.deployed; }));
    dto.bench_capacity = balance.benchSize;
    dto.remaining_ban_capacity = std::max(0,
        ChessManagementRules::maximumBanCount(state, content) - static_cast<int>(state.bannedRoleIds.size()));
    int requiredExperience{};
    for (int level = state.level; level < balance.maxLevel; ++level)
    {
        requiredExperience += balance.expTable.at(level);
    }
    dto.experience_to_max_level = std::max(0, requiredExperience - state.experience);
    for (int fight = state.fight + 1; fight <= balance.totalFights; ++fight)
    {
        const bool boss = balance.bossInterval > 0 && fight % balance.bossInterval == 0;
        dto.remaining_campaign_experience += boss ? balance.bossBattleExp : balance.battleExp;
    }
    dto.paid_experience_needed = std::max(0,
        dto.experience_to_max_level - dto.remaining_campaign_experience);
    const auto odds = queryChessShopOdds(state, content, state.level);
    dto.odds = shopOddsSummaryDto(odds);
    std::set<int> targets(roleIds.begin(), roleIds.end());
    if (targets.empty())
    {
        for (const auto& [id, piece] : state.roster) targets.insert(piece.roleId);
    }
    constexpr std::array requiredCopies{1, 3, 9};
    for (const int roleId : targets)
    {
        const auto* role = content.role(roleId);
        assert(role);
        const auto copies = queryChessRoleCopies(state, roleId);
        RoleUpgradeDto progress{};
        progress.role_id = roleId;
        progress.name = role->Name;
        progress.cost = content.effectiveTier(roleId, state.backboneConvertedRoleId);
        progress.owned_copies = copies.ownedCopies;
        progress.highest_star = copies.highestStar;
        progress.copies_to_three_star = std::max(0, 9 - copies.ownedCopies);
        if (copies.highestStar < 3)
        {
            progress.next_star = copies.highestStar + 1;
            progress.copies_to_next_star = std::max(0,
                requiredCopies.at(copies.highestStar) - copies.ownedCopies);
        }
        const auto& tier = odds.tiers.at(progress.cost - 1);
        progress.pool_role_count = static_cast<int>(tier.availableRoleIds.size());
        if (std::ranges::contains(tier.availableRoleIds, roleId))
        {
            progress.probability_per_slot = tier.probability / progress.pool_role_count;
        }
        dto.roles.push_back(std::move(progress));
    }
    return dto;
}

std::optional<CatalogDto> inspectCatalogDto(
    const ChessGameSession& session,
    const CatalogParams& params,
    CatalogDetail detail)
{
    const auto& content = session.content();
    CatalogDto dto{};
    dto.content_fingerprint = chessSha256Hex(content.contentFingerprint());
    dto.talent = chessTalentId(session.state().talent);
    dto.talent_description = session.observe().talentDescription;
    for (const int roleId : params.role_ids)
    {
        if (!content.role(roleId)) return std::nullopt;
        dto.roles.push_back(roleDto(content, roleId, detail));
    }
    for (const int itemId : params.item_ids)
    {
        const auto equipment = inspectEquipmentDto(session, itemId);
        if (!equipment) return std::nullopt;
        dto.equipment.push_back(equipmentInfoDto(content, itemId, EquipmentProjection::Detailed,
            detail == CatalogDetail::Full ? EffectDescriptionStyle::Full : EffectDescriptionStyle::Compact));
    }
    for (const auto& name : params.combo_names)
    {
        const auto found = std::ranges::find(content.combos(), name, &ComboDef::name);
        if (found == content.combos().end() || found->isNpcOnly) return std::nullopt;
        const auto metadata = chessComboMetadata(content, *found, 0, 0, -1, 0, {},
            detail == CatalogDetail::Full ? EffectDescriptionStyle::Full : EffectDescriptionStyle::Compact);
        CatalogComboDto combo{};
        combo.name = metadata.name;
        combo.members = metadata.members;
        for (const auto& threshold : metadata.thresholds)
        {
            combo.thresholds.push_back(comboThresholdDto(threshold));
        }
        dto.combos.push_back(std::move(combo));
    }
    return dto;
}

ChessInstanceInspectionDto chessInstanceInspectionDto(
    const ChessGameSession& session,
    const ChessSessionPiece& piece)
{
    const auto analysis = queryChessInstance(
        session.state(),
        session.content(),
        piece.instanceId);
    ChessInstanceInspectionDto dto;
    const auto* role = session.content().role(analysis.piece.roleId);
    assert(role);
    dto.chess.instance_id = analysis.piece.instanceId;
    dto.chess.role_id = analysis.piece.roleId;
    dto.chess.name = role->Name;
    dto.chess.star = analysis.piece.star;
    dto.chess.cost = analysis.tier;
    dto.chess.deployed = analysis.piece.deployed;
    dto.chess.fights_won = analysis.piece.fightsWon;
    dto.chess.luck_stacks = analysis.piece.luckStacks;
    dto.chess.late_bloomer_chosen = analysis.piece.lateBloomerChosen;
    dto.chess.luck_chance_percent = analysis.luckChancePercent;
    dto.chess.current_stats = roleStatsDto(analysis.currentStats);
    dto.chess.current_stats_note = "已計入星級與勝場成長；羈絆與裝備特殊效果於開戰時套用";
    dto.one_star_equivalent_copies = analysis.oneStarEquivalentCopies;
    dto.same_star_copies = analysis.sameStarCopies;
    dto.copies_required_for_next_star = analysis.copiesRequiredForNextStar;
    for (const auto& equipment : analysis.equipment)
    {
        dto.equipment.push_back({
            equipment.instanceId,
            equipmentInfoDto(session.content(), equipment.itemId),
            equipment.assignedChessInstanceId,
        });
    }
    for (const auto& synergy : analysis.synergyContributions)
    {
        dto.synergy_contributions.push_back(comboDto(synergy));
    }
    return dto;
}

std::optional<ChessInstanceInspectionDto> inspectChessInstanceDto(
    const ChessGameSession& session,
    int chessInstanceId)
{
    const auto piece = session.state().roster.find(chessInstanceId);
    if (piece == session.state().roster.end())
    {
        return std::nullopt;
    }
    return chessInstanceInspectionDto(session, piece->second);
}

BanInspectionDto banInspectionDto(const ChessGameSession& session)
{
    const auto analysis = queryChessBans(
        session.state(),
        session.content(),
        session.legalActions());
    BanInspectionDto dto;
    dto.current_ban_count = analysis.currentBanCount;
    dto.maximum_ban_count = analysis.maximumBanCount;
    dto.remaining_ban_capacity = analysis.remainingBanCapacity;
    const auto mapGroups = [&](const std::vector<ChessBanTierGroup>& groups) {
        std::vector<BanInspectionDto::TierGroup> result;
        for (const auto& group : groups)
        {
            BanInspectionDto::TierGroup dtoGroup;
            dtoGroup.cost = group.cost;
            for (const int roleId : group.roleIds)
            {
                const auto* role = session.content().role(roleId);
                assert(role);
                dtoGroup.roles.push_back({roleId, role->Name});
            }
            result.push_back(std::move(dtoGroup));
        }
        return result;
    };
    dto.current_bans_by_cost = mapGroups(analysis.currentBansByCost);
    dto.eligible_bans_by_cost = mapGroups(analysis.eligibleBansByCost);
    dto.effect_timing = analysis.effectTiming;
    dto.forced_phase_note = analysis.forcedPhaseNote;
    return dto;
}

std::string semanticEventTypeId(ChessSemanticEventType type)
{
    switch (type)
    {
    case ChessSemanticEventType::ShopRefreshed: return "shop_refreshed";
    case ChessSemanticEventType::ShopLockChanged: return "shop_lock_changed";
    case ChessSemanticEventType::ChessPurchased: return "chess_purchased";
    case ChessSemanticEventType::ChessMerged: return "chess_merged";
    case ChessSemanticEventType::ChessSold: return "chess_sold";
    case ChessSemanticEventType::ExperiencePurchased: return "experience_purchased";
    case ChessSemanticEventType::LevelChanged: return "level_changed";
    case ChessSemanticEventType::DeploymentChanged: return "deployment_changed";
    case ChessSemanticEventType::RoleBanned: return "role_banned";
    case ChessSemanticEventType::PositionSwapOptionChanged: return "position_swap_option_changed";
    case ChessSemanticEventType::EnemyPlanRerolled: return "enemy_plan_rerolled";
    case ChessSemanticEventType::EquipmentAcquired: return "equipment_acquired";
    case ChessSemanticEventType::EquipmentAssigned: return "equipment_assigned";
    case ChessSemanticEventType::LegendaryEquipmentPurchased: return "legendary_equipment_purchased";
    case ChessSemanticEventType::BattlePrepared: return "battle_prepared";
    case ChessSemanticEventType::MapChosen: return "map_chosen";
    case ChessSemanticEventType::FormationSwapped: return "formation_swapped";
    case ChessSemanticEventType::BattleStarted: return "battle_started";
    case ChessSemanticEventType::BattleEnded: return "battle_ended";
    case ChessSemanticEventType::GoldAwarded: return "gold_awarded";
    case ChessSemanticEventType::FightAdvanced: return "fight_advanced";
    case ChessSemanticEventType::RewardOffered: return "reward_offered";
    case ChessSemanticEventType::RewardChosen: return "reward_chosen";
    case ChessSemanticEventType::InternalSkillAcquired: return "internal_skill_acquired";
    case ChessSemanticEventType::ChallengeCompleted: return "challenge_completed";
    case ChessSemanticEventType::CampaignCompleted: return "campaign_completed";
    case ChessSemanticEventType::RunFinished: return "run_finished";
    case ChessSemanticEventType::ForcedBansSkipped: return "forced_bans_skipped";
    case ChessSemanticEventType::FreeShopRefreshGranted: return "free_shop_refresh_granted";
    case ChessSemanticEventType::FreeShopRefreshConsumed: return "free_shop_refresh_consumed";
    case ChessSemanticEventType::ExperienceAwarded: return "experience_awarded";
    case ChessSemanticEventType::FormationChanged: return "formation_changed";
    case ChessSemanticEventType::OpeningTalentBansQueued: return "opening_talent_bans_queued";
    case ChessSemanticEventType::OpeningTalentShopRefreshed: return "opening_talent_shop_refreshed";
    case ChessSemanticEventType::TalentComboChosen: return "talent_combo_chosen";
    case ChessSemanticEventType::LateBloomerChosen: return "late_bloomer_chosen";
    case ChessSemanticEventType::LateBloomerEvolved: return "late_bloomer_evolved";
    case ChessSemanticEventType::LuckGranted: return "luck_granted";
    case ChessSemanticEventType::LuckMerged: return "luck_merged";
    case ChessSemanticEventType::ShopGuaranteeQueued: return "shop_guarantee_queued";
    case ChessSemanticEventType::ShopGuaranteeInjected: return "shop_guarantee_injected";
    case ChessSemanticEventType::ShopGuaranteeCancelled: return "shop_guarantee_cancelled";

    }
    std::unreachable();
}

SemanticEventDto semanticEventDto(
    const ChessGameContent& content,
    const ChessSemanticEvent& event)
{
    SemanticEventDto dto;
    dto.type = semanticEventTypeId(event.type);
    if (event.type == ChessSemanticEventType::GoldAwarded)
    {
        dto.base_gold = event.primaryId;
        dto.interest_gold = event.secondaryId;
        dto.other_gold = event.value - event.primaryId - event.secondaryId;
        dto.total_gold = event.value;
        if (event.stableId.starts_with("combo:"))
        {
            int comboId{};
            const auto idText = std::string_view(event.stableId).substr(6);
            const auto parsed = std::from_chars(
                idText.data(),
                idText.data() + idText.size(),
                comboId);
            if (parsed.ec == std::errc{} && parsed.ptr == idText.data() + idText.size())
            {
                const auto combo = std::ranges::find(content.combos(), comboId, &ComboDef::id);
                if (combo != content.combos().end()) dto.other_gold_source = combo->name;
            }
        }
        return dto;
    }
    if (event.type == ChessSemanticEventType::ChessMerged && event.merge)
    {
        const auto* role = content.role(event.secondaryId);
        assert(role);
        dto.role_id = event.secondaryId;
        dto.role_name = role->Name;
        dto.consumed_instance_ids = event.merge->consumedInstanceIds;
        dto.new_instance_id = event.primaryId;
        dto.result_star = event.value;
        dto.inherited_fights_won = event.merge->inheritedFightsWon;
        dto.deployed = event.merge->deployed;
        dto.transferred_equipment_instance_ids = event.merge->transferredEquipmentInstanceIds;
        dto.recursive_merge_followed = event.merge->recursiveMergeFollowed;
        return dto;
    }
    if (event.type == ChessSemanticEventType::EnemyPlanRerolled && event.enemyPlanReroll)
    {
        dto.cost = event.enemyPlanReroll->cost;
        dto.previous_enemy_plan_key = std::format(
            "0x{:016x}",
            event.enemyPlanReroll->previousEnemyPlanKey);
        dto.new_enemy_plan_key = std::format(
            "0x{:016x}",
            event.enemyPlanReroll->newEnemyPlanKey);
        dto.effect = "下一次準備戰鬥時重新生成敵方陣容、裝備、地圖與戰鬥種子";
        return dto;
    }
    dto.primary_id = event.primaryId;
    dto.secondary_id = event.secondaryId;
    dto.value = event.value;
    dto.stable_id = event.stableId;
    return dto;
}
bool deploymentChanged(const ChessSessionState& before, const ChessSessionState& after)
{
    if (before.roster.size() != after.roster.size())
    {
        return true;
    }
    for (const auto& [instanceId, piece] : before.roster)
    {
        const auto found = after.roster.find(instanceId);
        if (found == after.roster.end() || found->second.deployed != piece.deployed)
        {
            return true;
        }
    }
    return false;
}

SummaryActionResultDto summaryActionResultDto(
    const ChessGameSession& session,
    const ChessSessionState& before,
    const ChessActionResult& actionResult,
    ChessActionType actionType)
{
    const auto& after = session.state();
    SummaryActionResultDto dto{};
    dto.accepted = actionResult.accepted;
    dto.error_code = ruleErrorId(actionResult.error);
    dto.description = actionResult.description;
    for (const auto& event : actionResult.events)
    {
        dto.events.push_back(semanticEventTypeId(event.type));
        if (event.type == ChessSemanticEventType::ChessMerged)
        {
            const auto* role = session.content().role(event.secondaryId);
            assert(role);
            dto.changes.merged_units.push_back({
                event.secondaryId,
                role->Name,
                event.primaryId,
                event.value,
            });
        }
    }
    const auto assignDelta = [](std::optional<int>& field, int value) {
        if (value != 0)
        {
            field = value;
        }
    };
    assignDelta(dto.changes.money, after.money - before.money);
    assignDelta(dto.changes.experience, after.experience - before.experience);
    assignDelta(dto.changes.level, after.level - before.level);
    assignDelta(dto.changes.fight, after.fight - before.fight);
    dto.changes.shop_changed = after.shop != before.shop;
    dto.changes.roster_changed = after.roster != before.roster;
    dto.changes.deployment_changed = deploymentChanged(before, after);
    dto.changes.equipment_changed = after.equipmentInventory != before.equipmentInventory;
    dto.changes.bans_changed = after.bannedRoleIds != before.bannedRoleIds;
    dto.changes.reward_changed = after.pendingRewards != before.pendingRewards;
    dto.changes.prepared_battle_changed = after.preparedBattle != before.preparedBattle;
    for (const auto& event : actionResult.events)
    {
        switch (event.type)
        {
        case ChessSemanticEventType::ShopRefreshed:
            dto.changes.shop_changed = true;
            break;
        case ChessSemanticEventType::ChessPurchased:
        case ChessSemanticEventType::ChessMerged:
        case ChessSemanticEventType::ChessSold:
            dto.changes.roster_changed = true;
            break;
        case ChessSemanticEventType::DeploymentChanged:
        case ChessSemanticEventType::FormationChanged:
            dto.changes.deployment_changed = true;
            break;
        case ChessSemanticEventType::EquipmentAcquired:
        case ChessSemanticEventType::EquipmentAssigned:
        case ChessSemanticEventType::LegendaryEquipmentPurchased:
            dto.changes.equipment_changed = true;
            break;
        case ChessSemanticEventType::RoleBanned:
            dto.changes.bans_changed = true;
            break;
        case ChessSemanticEventType::RewardOffered:
        case ChessSemanticEventType::RewardChosen:
        case ChessSemanticEventType::TalentComboChosen:
        case ChessSemanticEventType::ForcedBansSkipped:
            dto.changes.reward_changed = true;
            break;
        case ChessSemanticEventType::BattlePrepared:
        case ChessSemanticEventType::MapChosen:
        case ChessSemanticEventType::FormationSwapped:
        case ChessSemanticEventType::BattleStarted:
        case ChessSemanticEventType::BattleEnded:
            dto.changes.prepared_battle_changed = true;
            break;
        default:
            break;
        }
    }
    dto.phase = phaseText(after.phase);
    dto.money = after.money;
    dto.experience = after.experience;
    dto.level = after.level;
    dto.fight = after.fight;
    dto.shop_locked = after.shopLocked;
    dto.free_shop_refresh_available = after.freeShopRefreshAvailable;
    const auto observation = session.observe();
    const auto compact = observationDto(observation, session.content(), ObservationDetail::Compact);
    if (dto.changes.shop_changed)
    {
        dto.changes.shop = compact.shop;
    }
    if (dto.changes.roster_changed)
    {
        dto.changes.roster_upserts.emplace();
        dto.changes.removed_instance_ids.emplace();
        std::set<int> changedRoles;
        for (const auto& piece : observation.roster)
        {
            const auto found = before.roster.find(piece.instanceId);
            if (found == before.roster.end() || found->second != piece)
            {
                dto.changes.roster_upserts->push_back(pieceDto(session.content(), observation, piece, false));
                changedRoles.insert(piece.roleId);
            }
        }
        for (const auto& [id, piece] : before.roster)
        {
            if (!after.roster.contains(id))
            {
                dto.changes.removed_instance_ids->push_back(id);
                changedRoles.insert(piece.roleId);
            }
        }
        const std::vector<int> roleIds(changedRoles.begin(), changedRoles.end());
        if (!roleIds.empty()) dto.changes.upgrade_progress = planDto(session, roleIds).roles;
    }
    if (dto.changes.deployment_changed) dto.changes.formation_slots = compact.formation_slots;
    if (dto.changes.equipment_changed) dto.changes.equipment_inventory = compact.equipment_inventory;
    if (dto.changes.bans_changed)
    {
        dto.changes.bans = std::vector<int>(after.bannedRoleIds.begin(), after.bannedRoleIds.end());
    }
    if (dto.changes.reward_changed) dto.changes.pending_reward = compact.pending_reward;
    if (before.backboneConvertedRoleId != after.backboneConvertedRoleId)
        dto.changes.backbone_conversion = compact.backbone_conversion;
    if (dto.changes.prepared_battle_changed) dto.changes.prepared_battle = compact.prepared_battle;
    if (dto.changes.roster_changed || dto.changes.equipment_changed || dto.changes.deployment_changed
        || before.selectedTalentComboId != after.selectedTalentComboId)
    {
        dto.changes.combos = compact.combos;
    }
    for (const auto& legal : session.legalActions())
    {
        dto.legal_action_types.push_back(chessActionTypeId(legal.type));
    }
    dto.state_hash = chessSha256Hex(observation.stateHash);
    if (actionType == ChessActionType::StartBattle && session.lastBattleResult())
    {
        const auto& battle = *session.lastBattleResult();
        dto.battle = SummaryBattleDto{
            battleOutcomeId(battle.summary.outcome),
            chessBattleOutcomeDescription(battle.summary.outcome),
            battle.summary.endFrame,
        };
    }
    return dto;
}

CompactRejectedActionResultDto compactRejectedActionResultDto(
    const ChessGameSession& session,
    const ChessActionResult& actionResult)
{
    assert(!actionResult.accepted);
    CompactRejectedActionResultDto dto;
    dto.accepted = false;
    dto.error_code = ruleErrorId(actionResult.error);
    dto.description = actionResult.description;
    dto.next_observation.phase = phaseText(session.observe().phase);
    for (const auto& legal : session.legalActions())
    {
        dto.next_observation.legal_action_types.push_back(
            chessActionTypeId(legal.type));
    }
    dto.next_observation.state_hash = chessSha256Hex(session.observe().stateHash);
    return dto;
}

ActionResultDto actionResultDto(
    const ChessGameSession& session,
    const ChessActionResult& actionResult,
    ChessActionType actionType,
    ActionResponseDetail detail)
{
    assert(detail != ActionResponseDetail::Summary);
    const auto observationDetail = detail == ActionResponseDetail::Full
        ? ObservationDetail::Full
        : ObservationDetail::Compact;
    const auto legalActions = session.legalActions();
    ActionResultDto dto;
    dto.accepted = actionResult.accepted;
    dto.error_code = ruleErrorId(actionResult.error);
    dto.description = actionResult.description;
    dto.next_observation = observationDto(
        session.observe(),
        session.content(),
        observationDetail,
        {},
        legalActions);
    dto.replay_sequence = actionResult.replaySequence;
    if (detail == ActionResponseDetail::Full)
    {
        dto.evidence_hash = chessEvidenceHashHex(actionResult.evidenceHash);
    }
    for (const auto& event : actionResult.events)
    {
        dto.events.push_back(semanticEventDto(session.content(), event));
    }
    if (actionResult.accepted
        && detail == ActionResponseDetail::Full
        && actionType == ChessActionType::StartBattle
        && session.lastBattlePrepared()
        && session.lastBattleResult())
    {
        dto.battle = battleResultDto(
            session.content(),
            *session.lastBattlePrepared(),
            *session.lastBattleResult(),
            BattleReportDetail::Full);
    }
    return dto;
}

std::string battleOutcomeId(Battle::BattleOutcome outcome)
{
    switch (outcome)
    {
    case Battle::BattleOutcome::InProgress: return "in_progress";
    case Battle::BattleOutcome::PlayerVictory: return "player_victory";
    case Battle::BattleOutcome::PlayerDefeat: return "player_defeat";
    case Battle::BattleOutcome::Timeout: return "timeout";
    }
    std::unreachable();
}

BattleEffectActivationDto battleEffectActivationDto(
    const ChessBattleEffectActivation& activation,
    bool includeDescription)
{
    BattleEffectActivationDto dto;
    dto.type = activation.type;
    if (includeDescription)
    {
        dto.description = activation.description;
    }
    dto.frame = activation.frame;
    dto.source_unit_id = activation.sourceUnitId;
    dto.source_name = activation.sourceName;
    if (activation.sourceTeam.has_value())
    {
        dto.source_team = chessBattleTeamName(*activation.sourceTeam);
    }
    dto.source_kind = activation.sourceKind;
    dto.target_unit_id = activation.targetUnitId;
    dto.target_name = activation.targetName;
    if (activation.targetTeam.has_value())
    {
        dto.target_team = chessBattleTeamName(*activation.targetTeam);
    }
    dto.value = activation.value;
    dto.duration_frames = activation.durationFrames;
    dto.previous_value = activation.previousValue;
    dto.new_value = activation.newValue;
    dto.delta = activation.delta;
    dto.ability_id = activation.abilityId;
    dto.ability_name = activation.abilityName;
    dto.poison_percent = activation.poisonPercent;
    dto.scheduled_ticks = activation.scheduledTicks;
    dto.source_projectile_id = activation.sourceProjectileId;
    dto.opposing_projectile_id = activation.opposingProjectileId;
    dto.source_value_before = activation.sourceValueBefore;
    dto.opposing_value_before = activation.opposingValueBefore;
    dto.cancelled_potential_damage = activation.cancelledPotentialDamage;
    dto.source_value_after = activation.sourceValueAfter;
    dto.opposing_value_after = activation.opposingValueAfter;
    dto.stack_count = activation.stackCount;
    return dto;
}

BattleImportantEffectDto battleImportantEffectDto(
    const ChessBattleImportantEffect& effect)
{
    BattleImportantEffectDto dto;
    dto.type = effect.type;
    dto.source_unit_id = effect.sourceUnitId;
    dto.source_name = effect.sourceName;
    if (effect.sourceTeam.has_value())
    {
        dto.source_team = chessBattleTeamName(*effect.sourceTeam);
    }
    dto.source_kind = effect.sourceKind;
    dto.target_unit_id = effect.targetUnitId;
    dto.target_name = effect.targetName;
    if (effect.targetTeam.has_value())
    {
        dto.target_team = chessBattleTeamName(*effect.targetTeam);
    }
    dto.count = effect.count;
    dto.value = effect.value;
    dto.attack_delta = effect.attackDelta;
    dto.defence_delta = effect.defenceDelta;
    dto.description = effect.description;
    return dto;
}

BattleUnitStatsDto battleUnitStatsDto(
    const ChessBattleUnitAnalysis& analysis,
    BattleReportDetail detail)
{
    BattleUnitStatsDto dto;
    dto.unit_id = analysis.unitId;
    dto.role_id = analysis.roleId;
    dto.name = analysis.name;
    dto.team = chessBattleTeamName(analysis.team);
    dto.star = analysis.star;
    dto.damage_dealt = analysis.damageDealt;
    dto.damage_taken = analysis.damageTaken;
    dto.kills = analysis.kills;
    if (detail == BattleReportDetail::Summary)
    {
        return dto;
    }
    const bool full = detail == BattleReportDetail::Full;
    const auto assignMetric = [full](std::optional<int>& field, int value)
    {
        if (full || value != 0)
        {
            field = value;
        }
    };
    assignMetric(dto.healing_done, analysis.healingDone);
    assignMetric(dto.magic_points_restored, analysis.magicPointsRestored);
    assignMetric(dto.magic_points_drained, analysis.magicPointsDrained);
    assignMetric(dto.magic_points_drain_events, analysis.magicPointsDrainEvents);
    assignMetric(
        dto.projectile_potential_damage_cancelled,
        analysis.projectilePotentialDamageCancelled);
    assignMetric(dto.projectile_cancellations, analysis.projectileCancellations);
    assignMetric(dto.blocks, analysis.blocks);
    assignMetric(dto.dodges, analysis.dodges);
    assignMetric(dto.poison_payload_events, analysis.poisonPayloadEvents);
    assignMetric(dto.poison_application_events, analysis.poisonApplicationEvents);
    assignMetric(dto.poison_ticks, analysis.poisonTicks);
    assignMetric(dto.poison_damage, analysis.poisonDamage);
    assignMetric(dto.bleed_applications, analysis.bleedApplications);
    assignMetric(dto.hitstun_applications, analysis.hitstunApplications);
    assignMetric(dto.hitstun_duration_frames, analysis.hitstunDurationFrames);
    assignMetric(dto.stun_applications, analysis.stunApplications);
    assignMetric(dto.stun_duration_frames, analysis.stunDurationFrames);
    assignMetric(dto.knockback_applications, analysis.knockbackApplications);
    assignMetric(dto.magic_block_applications, analysis.magicBlockApplications);
    assignMetric(dto.magic_block_duration_frames, analysis.magicBlockDurationFrames);
    assignMetric(dto.cooldown_manipulations, analysis.cooldownManipulations);
    assignMetric(dto.cooldown_manipulation_frames, analysis.cooldownManipulationFrames);
    assignMetric(dto.invulnerability_triggers, analysis.invulnerabilityTriggers);
    assignMetric(dto.death_prevention_triggers, analysis.deathPreventionTriggers);
    assignMetric(dto.luck_successes, analysis.luckSuccesses);
    assignMetric(dto.luck_failures, analysis.luckFailures);
    assignMetric(dto.luck_ultimate_submissions, analysis.luckUltimateSubmissions);
    assignMetric(dto.enemy_attack_debuff, analysis.enemyAttackDebuff);
    assignMetric(dto.enemy_defence_debuff, analysis.enemyDefenceDebuff);
    if (full)
    {
        dto.initial_combat_stats = roleStatsDto(analysis.initialCombatStats);
        dto.initial_stat_delta_from_special_effects =
            roleStatsDto(analysis.initialStatDeltaFromSpecialEffects);
    }
    BattleUnitStatsDto::DamageBreakdown breakdown;
    assignMetric(breakdown.skill, analysis.damageBreakdown.skill);
    assignMetric(breakdown.basic_attack, analysis.damageBreakdown.basicAttack);
    assignMetric(breakdown.status, analysis.damageBreakdown.status);
    assignMetric(breakdown.combo, analysis.damageBreakdown.combo);
    assignMetric(breakdown.equipment, analysis.damageBreakdown.equipment);
    assignMetric(breakdown.other, analysis.damageBreakdown.other);
    if (full
        || breakdown.skill
        || breakdown.basic_attack
        || breakdown.status
        || breakdown.combo
        || breakdown.equipment
        || breakdown.other)
    {
        dto.damage_breakdown = std::move(breakdown);
    }
    if (full || !analysis.skillDamage.empty())
    {
        dto.skill_damage.emplace();
        for (const auto& damage : analysis.skillDamage)
        {
            dto.skill_damage->push_back({damage.skillId, damage.name, damage.damage});
        }
    }
    if (full || !analysis.nonSkillDamageSources.empty())
    {
        dto.non_skill_damage_sources.emplace();
        for (const auto& damage : analysis.nonSkillDamageSources)
        {
            dto.non_skill_damage_sources->push_back({
                damage.skillId,
                damage.name,
                damage.damage,
            });
        }
    }
    return dto;
}

namespace
{
constexpr std::array<std::string_view, 8> kBattleSections{
    "survivors", "unit_stats", "death_order", "initial_board", "board",
    "important_effects", "effect_activations", "key_events"};

using BattleStatsFields = std::map<std::string, glz::raw_json>;

BattleStatsFields battleStatsFields(const BattleUnitStatsDto& stats)
{
    auto fields = readJson<BattleStatsFields>(writeJson(stats));
    assert(fields);
    return std::move(*fields);
}

glz::raw_json projectBattleStats(
    const ChessBattleUnitAnalysis& analysis,
    BattleReportDetail detail,
    const InspectLastBattleParams& params)
{
    auto stats = battleUnitStatsDto(analysis, params.metrics ? BattleReportDetail::Full : detail);
    if (params.metrics)
    {
        auto fields = battleStatsFields(stats);
        constexpr std::array<std::string_view, 5> identity{"unit_id", "role_id", "name", "team", "star"};
        std::erase_if(fields, [&](const auto& entry) {
            return !std::ranges::contains(identity, entry.first)
                && !std::ranges::contains(*params.metrics, entry.first);
        });
        return glz::raw_json(writeJson(fields));
    }
    if (detail != BattleReportDetail::Full)
    {
        stats.damage_breakdown.reset();
        stats.skill_damage.reset();
        stats.non_skill_damage_sources.reset();
    }
    return glz::raw_json(writeJson(stats));
}
}

bool validBattleReportParams(const InspectLastBattleParams& params)
{
    if (params.sections && std::ranges::any_of(*params.sections,
        [](const auto& section) { return !std::ranges::contains(kBattleSections, section); })) return false;
    if (params.metrics)
    {
        const auto fields = battleStatsFields(battleUnitStatsDto({}, BattleReportDetail::Full));
        if (std::ranges::any_of(*params.metrics,
            [&](const auto& metric) { return !fields.contains(metric); })) return false;
    }
    return true;
}

std::vector<PreparedUnitDto> previewRosterStatsDto(
    const ChessGameSession& session, const ChessGameSession& baseline)
{
    const auto analyze = [](const ChessGameSession& source) {
        const auto prepared = source.state().preparedBattle
            ? *source.state().preparedBattle
            : ChessBattlePlanner::prepareRosterPreview(source.state(), source.content());
        return analyzePreparedChessBattle(prepared, source.content(), kChessBattleFrameLimit, std::nullopt);
    };
    const auto analysis = analyze(session);
    const auto before = analyze(baseline);
    std::vector<PreparedUnitDto> result;
    for (const auto& unit : analysis.units)
    {
        if (unit.team != 0) continue;
        PreparedUnitDto dto{};
        dto.unit_id = unit.unitId;
        dto.chess_instance_id = unit.chessInstanceId;
        dto.role_id = unit.roleId;
        dto.name = unit.name;
        dto.team = chessBattleTeamName(unit.team);
        dto.star = unit.star;
        dto.cost = unit.tier;
        dto.x = unit.x;
        dto.y = unit.y;
        if (unit.weaponItemId >= 0) dto.weapon = unit.weaponName;
        if (unit.armorItemId >= 0) dto.armor = unit.armorName;
        dto.preview_stats = roleStatsDto(unit.initializedCombatStats.value_or(unit.baselineStats));
        const auto prior = std::ranges::find(before.units, unit.chessInstanceId,
            &ChessPreparedBattleUnitAnalysis::chessInstanceId);
        if (prior != before.units.end())
        {
            dto.stat_delta = roleStatsDto(chessStatDelta(
                unit.initializedCombatStats.value_or(unit.baselineStats),
                prior->initializedCombatStats.value_or(prior->baselineStats)));
        }
        dto.stats_note = unit.initializedCombatStats ? analysis.initializedStatsNote : analysis.baselineStatsNote;
        result.push_back(std::move(dto));
    }
    return result;
}

BattleResultDto battleResultDto(
    const ChessGameContent& content,
    const PreparedChessBattle& prepared,
    const HeadlessBattleResult& battle,
    BattleReportDetail detail,
    const InspectLastBattleParams& params)
{
    BattleResultDto dto;
    const bool compact = detail == BattleReportDetail::Compact;
    const bool full = detail == BattleReportDetail::Full;
    const auto analysis = analyzeChessBattleResult(content, prepared, battle);
    dto.detail = full ? "full" : compact ? "compact" : "summary";
    const auto includes = [&](std::string_view section, bool defaultIncluded) {
        return params.sections ? std::ranges::contains(*params.sections, section) : defaultIncluded;
    };
    const auto matchesUnit = [&](int unitId) {
        return params.unit_ids.empty() || std::ranges::contains(params.unit_ids, unitId);
    };
    const auto matchesEffect = [&](const auto& effect) {
        const bool unitMatches = params.unit_ids.empty()
            || (effect.sourceUnitId && matchesUnit(*effect.sourceUnitId))
            || (effect.targetUnitId && matchesUnit(*effect.targetUnitId));
        return unitMatches && (params.effect_types.empty()
            || std::ranges::contains(params.effect_types, effect.type));
    };
    if (includes("initial_board", compact || full) || includes("board", full))
    {
        dto.initial_board = preparedBattleDto(
            content,
            prepared,
            full ? PreparedBattleDetail::Full : PreparedBattleDetail::Summary,
            kChessBattleFrameLimit);
        if (includes("board", full)) dto.initial_board->board = ChessAsciiBoard::render(prepared, content);
        else dto.initial_board->board.reset();
        std::erase_if(dto.initial_board->units, [&](const auto& unit) { return !matchesUnit(unit.unit_id); });
    }
    dto.outcome = battleOutcomeId(analysis.outcome);
    dto.outcome_description = analysis.outcomeDescription;
    dto.end_frame = analysis.endFrame;
    if (includes("survivors", true))
    {
        dto.survivors.emplace();
        for (const auto& survivor : analysis.survivors)
        {
            if (!matchesUnit(survivor.unitId)) continue;
            dto.survivors->push_back({
                survivor.unitId,
                survivor.chessInstanceId,
                survivor.roleId,
                survivor.name,
                chessBattleTeamName(survivor.team),
                survivor.hp,
                survivor.mp,
                survivor.summoned,
            });
        }
    }
    if (includes("unit_stats", true))
    {
        dto.unit_stats.emplace();
        for (const auto& unit : analysis.unitStats)
        {
            if (matchesUnit(unit.unitId)) dto.unit_stats->push_back(projectBattleStats(unit, detail, params));
        }
    }
    if (includes("important_effects", full))
    {
        dto.important_effects.emplace();
        for (const auto& effect : analysis.importantEffects)
        {
            if (matchesEffect(effect)) dto.important_effects->push_back(battleImportantEffectDto(effect));
        }
    }
    if (includes("effect_activations", full))
    {
        dto.effect_activations.emplace();
        for (const auto& activation : analysis.effectActivations)
        {
            if (matchesEffect(activation)) dto.effect_activations->push_back(battleEffectActivationDto(activation, full));
        }
    }
    if (includes("key_events", full))
    {
        dto.key_events.emplace();
        for (const auto& event : analysis.keyEvents) dto.key_events->push_back({event.frame, event.description});
    }
    if (includes("death_order", true))
    {
        dto.death_order.emplace();
        for (const auto& event : battle.report.events())
        {
            if (event.type == BattleReportEventType::Kill && matchesUnit(event.targetId))
            {
                dto.death_order->push_back({event.frame, event.targetId, event.targetName,
                    chessBattleTeamName(event.targetTeam), event.sourceId});
            }
        }
    }
    dto.summary = analysis.summary;
    dto.digest = chessSha256Hex(analysis.digest);
    return dto;
}

std::optional<BattleResultDto> inspectLastBattleDto(
    const ChessGameSession& session,
    BattleReportDetail detail,
    const InspectLastBattleParams& params)
{
    if (!session.lastBattlePrepared() || !session.lastBattleResult())
    {
        return std::nullopt;
    }
    return battleResultDto(
        session.content(),
        *session.lastBattlePrepared(),
        *session.lastBattleResult(),
        detail,
        params);
}

std::optional<BattleEventPageDto> inspectLastBattleEventsDto(
    const ChessGameSession& session,
    const BattleEventsParams& params,
    BattleEventDetail detail)
{
    if (!session.lastBattlePrepared() || !session.lastBattleResult())
    {
        return std::nullopt;
    }
    const auto analysis = analyzeChessBattleResult(
        session.content(),
        *session.lastBattlePrepared(),
        *session.lastBattleResult());
    const auto matches = [&](const ChessBattleEffectActivation& activation) {
        if (!params.unit_ids.empty())
        {
            const bool sourceMatches = activation.sourceUnitId
                && std::ranges::contains(params.unit_ids, *activation.sourceUnitId);
            const bool targetMatches = activation.targetUnitId
                && std::ranges::contains(params.unit_ids, *activation.targetUnitId);
            if (!sourceMatches && !targetMatches)
            {
                return false;
            }
        }
        if (!params.effect_types.empty()
            && !std::ranges::contains(params.effect_types, activation.type))
        {
            return false;
        }
        if (params.frame_range)
        {
            if (params.frame_range->start
                && activation.frame < *params.frame_range->start)
            {
                return false;
            }
            if (params.frame_range->end
                && activation.frame > *params.frame_range->end)
            {
                return false;
            }
        }
        return true;
    };

    BattleEventPageDto dto;
    dto.detail = detail == BattleEventDetail::Full ? "full" : "compact";
    dto.cursor = params.cursor;
    int matchedIndex{};
    for (const auto& activation : analysis.effectActivations)
    {
        if (!matches(activation))
        {
            continue;
        }
        if (matchedIndex >= params.cursor
            && static_cast<int>(dto.events.size()) < params.limit)
        {
            dto.events.push_back(battleEffectActivationDto(
                activation,
                detail == BattleEventDetail::Full));
        }
        ++matchedIndex;
    }
    dto.returned_count = static_cast<int>(dto.events.size());
    dto.total_matching_count = matchedIndex;
    if (params.cursor + dto.returned_count < dto.total_matching_count)
    {
        dto.next_cursor = params.cursor + dto.returned_count;
    }
    dto.digest = chessSha256Hex(analysis.digest);
    return dto;
}

std::string checkpointErrorId(ChessCheckpointError error)
{
    switch (error)
    {
    case ChessCheckpointError::None: return "none";
    case ChessCheckpointError::Malformed: return "save_not_found_or_malformed";
    case ChessCheckpointError::IncompatibleGameVersion: return "save_game_version_mismatch";
    case ChessCheckpointError::IncompatibleContent: return "save_content_mismatch";
    case ChessCheckpointError::UnrepresentableSnapshot: return "save_snapshot_unrepresentable";
    case ChessCheckpointError::UnstableBoundary: return "unstable_boundary";
    }
    std::unreachable();
}

SaveSlotDto saveSlotDto(const ChessSaveSlotSummary& slot)
{
    return {
        slot.slotId,
        slot.revision,
        slot.label,
        slot.fight,
        slot.level,
        slot.money,
        slot.rosterCount,
        slot.replaySequence,
        chessSha256Hex(slot.stateHash),
        chessTalentId(slot.talent),
    };
}

std::vector<SaveSlotDto> saveSlotDtos(
    const std::vector<ChessSaveSlotSummary>& slots)
{
    std::vector<SaveSlotDto> result;
    result.reserve(slots.size());
    for (const auto& slot : slots)
    {
        result.push_back(saveSlotDto(slot));
    }
    return result;
}

SessionObservationDto sessionObservationDto(
    const ChessGameSession& session,
    const ChessSaveStore& saves,
    ObservationDetail detail)
{
    SessionObservationDto result{};
    const auto legalActions = session.legalActions();
    result.game_state = observationDto(
        session.observe(),
        session.content(),
        detail,
        {},
        legalActions);
    if (detail == ObservationDetail::Full)
    {
        result.save_slots = saveSlotDtos(saves.list());
        result.operations = std::vector<std::string>{
            "inspect_role",
            "inspect_shop_slot",
            "inspect_shop",
            "get_shop_odds",
            "inspect_chess_instance",
            "inspect_bans",
            "inspect_combo",
            "inspect_equipment",
            "inspect_challenge",
            "inspect_prepared_battle",
            "inspect_last_battle",
            "inspect_last_battle_events",
            "list_saves",
            "inspect_save",
            "save_game",
            "load_game",
            "export_save_file",
            "import_save_file",
            "export_replay",
        };
        result.load_consequence = "載入會替換目前遊戲狀態、亂數與完整重播紀錄，捨棄存檔點之後的目前行動，但保留存檔目錄。";
    }
    return result;
}


}  // namespace KysChess::ProtocolDetail
