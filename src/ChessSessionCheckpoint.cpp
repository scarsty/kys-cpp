#include "ChessSessionCheckpoint.h"

#include "ChessGameSession.h"
#include "ChessManagementRules.h"
#include "ChessBattlePlanner.h"
#include "ChessRewardRules.h"
#include <glaze/json.hpp>

#include <cassert>
#include <stdexcept>
#include <utility>

namespace KysChess
{
std::string_view chessCheckpointErrorDescription(ChessCheckpointError error)
{
    switch (error)
    {
    case ChessCheckpointError::None: return {};
    case ChessCheckpointError::Malformed: return "檢查點格式不完整";
    case ChessCheckpointError::IncompatibleGameVersion: return "遊戲版本不相容";
    case ChessCheckpointError::IncompatibleContent: return "規則內容不相容";
    case ChessCheckpointError::UnrepresentableSnapshot: return "快照狀態無法還原";
    case ChessCheckpointError::UnstableBoundary: return "不在穩定決策邊界";
    }
    std::unreachable();
}

ChessSessionCheckpoint ChessSessionCheckpoint::capture(
    const ChessGameSession& session,
    std::uint64_t revision,
    std::string checkpointLabel)
{
    assert(session.isStableDecisionBoundary());
    auto replay = session.exportReplay();
    assert(replay);
    ChessSessionCheckpoint result;
    result.replay = std::move(*replay);
    result.state = session.state();
    result.random = session.random().state();
    result.snapshotHash = chessStateHash(result.state, session.random());
    result.saveRevision = revision;
    result.label = std::move(checkpointLabel);
    return result;
}

ChessCheckpointError ChessSessionCheckpoint::restore(ChessGameSession& session) const
{
    if (!session.isStableDecisionBoundary())
    {
        return ChessCheckpointError::UnstableBoundary;
    }
    if (!chessCheckpointVersionCompatible(
            *this,
            session.content_->gameVersion()))
    {
        return ChessCheckpointError::IncompatibleGameVersion;
    }
    if (session.content_->gameVersion() != "dev"
        && replay.header.contentFingerprint != session.content_->contentFingerprint())
    {
        return ChessCheckpointError::IncompatibleContent;
    }
    if (state.phase == ChessSessionPhase::BattleResolution
        || state.difficulty != session.content_->difficulty()
        || !session.content_->balance().allowsTalent(state.talent)
        || state.talent != replay.header.talent
        || state.options.talent != state.talent
        || !ChessManagementRules::formationIsValid(state, state.formationSlots))
    {
        return ChessCheckpointError::UnrepresentableSnapshot;
    }
    int chosenCount{};
    const auto& content = *session.content_;
    for (const auto& [id, piece] : state.roster)
    {
        if (!content.role(piece.roleId) || piece.luckStacks < 0
            || piece.luckStacks > session.content_->balance().talent(state.talent).luckStackCap
            || (state.talent != ChessTalentId::Gambler && piece.luckStacks != 0))
            return ChessCheckpointError::UnrepresentableSnapshot;
        if (piece.lateBloomerChosen) ++chosenCount;
        if (piece.star < 1 || piece.star > 4
            || (piece.lateBloomerChosen && (state.talent != ChessTalentId::LateBloomer || !state.lateBloomerSelectionUsed))
            || (piece.star == 4 && (!piece.lateBloomerChosen
                || piece.fightsWon < session.content_->balance().talent(state.talent).evolutionWins)))
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    if (chosenCount > 1 || (state.lateBloomerSelectionUsed && state.talent != ChessTalentId::LateBloomer))
        return ChessCheckpointError::UnrepresentableSnapshot;
    if (state.selectedTalentComboId != -1)
    {
        const auto combo = std::ranges::find(session.content_->combos(), state.selectedTalentComboId, &ComboDef::id);
        if (state.talent != ChessTalentId::Alliance || combo == session.content_->combos().end()
            || combo->isAntiCombo || combo->thresholds.empty())
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    const bool backbone = state.talent == ChessTalentId::Backbone;
    const auto& talent = content.balance().talent(state.talent);
    if (state.backboneConvertedRoleId != -1)
    {
        const auto* role = content.role(state.backboneConvertedRoleId);
        if (!backbone || !role || !talent.canConvertTier(role->Cost)
            || !std::ranges::contains(content.poolRoleIds(), state.backboneConvertedRoleId))
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    const bool pendingBackbone = std::ranges::contains(
        state.pendingRewards, ChessRewardKind::BackboneConversion, &ChessPendingReward::kind);
    if (pendingBackbone)
    {
        constexpr auto shopIndex = static_cast<std::size_t>(ChessRngStream::Shop) - 1;
        const ChessRunRandom initialRandom(replay.header.rootSeed);
        if (!backbone || state.phase != ChessSessionPhase::RewardChoice
            || state.pendingRewards.size() != 1
            || state.pendingRewards.front() != ChessRewardRules::backboneOpeningReward(content)
            || state.backboneConvertedRoleId != -1 || !state.shop.empty() || !state.roster.empty()
            || !state.shopGuarantees.empty() || !state.seenRoleIds.empty()
            || !state.rejectedRoleIds.empty() || !state.bannedRoleIds.empty() || state.fight != 0
            || !replay.decisions.empty() || random.rootSeed != replay.header.rootSeed
            || random.streams[shopIndex] != initialRandom.streamState(ChessRngStream::Shop))
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    else if (backbone)
    {
        const auto opening = ChessRewardRules::backboneOpeningReward(content);
        const auto choice = std::ranges::find(opening.options, state.backboneConvertedRoleId, &ChessRewardOption::value);
        if (replay.decisions.empty() || choice == opening.options.end()
            || replay.decisions.front().action.type != ChessActionType::ChooseReward
            || replay.decisions.front().action.rewardId != choice->id)
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    for (const auto& slot : state.shop)
    {
        if (slot.roleId >= 0 && (!std::ranges::contains(content.poolRoleIds(), slot.roleId)
            || !content.role(slot.roleId)
            || slot.tier != content.effectiveTier(slot.roleId, state.backboneConvertedRoleId)))
            return ChessCheckpointError::UnrepresentableSnapshot;
    }
    for (int roleId : state.shopGuarantees)
    {
        if (!backbone || !content.role(roleId) || state.bannedRoleIds.contains(roleId)
            || !std::ranges::contains(content.poolRoleIds(), roleId)
            || content.effectiveTier(roleId, state.backboneConvertedRoleId) != talent.targetTier
            || std::ranges::any_of(state.roster, [&](const auto& entry) {
                return entry.second.roleId == roleId && entry.second.star == 3;
            })) return ChessCheckpointError::UnrepresentableSnapshot;
    }
    if (state.phase == ChessSessionPhase::BattlePreparation
        && (!state.preparedBattle || state.preparedBattle->kind == PreparedChessBattleKind::Standalone
            || !ChessBattlePlanner::preparedRosterIsReady(state, content)))
        return ChessCheckpointError::UnrepresentableSnapshot;
    session.state_ = state;
    session.random_.restore(random);
    session.journal_ = ChessReplayJournal(replay);
    session.discardPendingTransition();
    session.lastBattleRuntime_.reset();
    session.lastBattleResult_.reset();
    session.lastBattlePrepared_.reset();
    return ChessCheckpointError::None;
}

ChessSessionCheckpointData ChessSessionCheckpoint::toData() const
{
    ChessSessionCheckpointData data;
    data.replay = chessReplayData(replay);
    data.state = state;
    data.random = random;
    data.snapshot_hash = chessSha256Hex(snapshotHash);
    data.save_revision = saveRevision;
    data.label = label;
    return data;
}

std::optional<ChessSessionCheckpoint> ChessSessionCheckpoint::fromData(
    const ChessSessionCheckpointData& data,
    ChessCheckpointError& error)
{
    ChessReplayJsonError replayError;
    auto replay = parseChessReplayData(data.replay, replayError);
    ChessSha256 hash{};
    try
    {
        hash = chessSha256FromHex(data.snapshot_hash);
    }
    catch (const std::invalid_argument&)
    {
        error = ChessCheckpointError::Malformed;
        return std::nullopt;
    }
    if (!replay)
    {
        error = ChessCheckpointError::Malformed;
        return std::nullopt;
    }
    ChessSessionCheckpoint result;
    result.replay = std::move(*replay);
    result.state = data.state;
    result.random = data.random;
    result.snapshotHash = hash;
    result.saveRevision = data.save_revision;
    result.label = data.label;
    if (!ChessManagementRules::formationIsValid(
            result.state,
            result.state.formationSlots))
    {
        error = ChessCheckpointError::UnrepresentableSnapshot;
        return std::nullopt;
    }
    error = ChessCheckpointError::None;
    return result;
}

std::string ChessSessionCheckpoint::serializeJson() const
{
    const auto result = glz::write_json(toData());
    return result ? result.value() : std::string{};
}

std::optional<ChessSessionCheckpoint> ChessSessionCheckpoint::parseJson(
    std::string_view json,
    ChessCheckpointError& error)
{
    ChessSessionCheckpointData data;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false, .error_on_missing_keys = true};
    if (glz::read<options>(data, json))
    {
        error = ChessCheckpointError::Malformed;
        return std::nullopt;
    }
    return fromData(data, error);
}

std::optional<ParsedChessSavePayload> parseChessSavePayload(
    std::string_view payload,
    ChessCheckpointError& error)
{
    ChessCheckpointError directError;
    if (auto checkpoint = ChessSessionCheckpoint::parseJson(payload, directError))
    {
        error = ChessCheckpointError::None;
        return ParsedChessSavePayload{std::move(*checkpoint), std::nullopt};
    }
    if (directError == ChessCheckpointError::UnrepresentableSnapshot)
    {
        error = directError;
        return std::nullopt;
    }

    ChessSaveSlotData slot;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false, .error_on_missing_keys = true};
    if (glz::read<options>(slot, payload))
    {
        error = ChessCheckpointError::Malformed;
        return std::nullopt;
    }

    auto checkpoint = ChessSessionCheckpoint::fromData(
        slot.checkpoint,
        error);
    if (!checkpoint)
    {
        return std::nullopt;
    }
    return ParsedChessSavePayload{std::move(*checkpoint), slot.scene};
}

}
