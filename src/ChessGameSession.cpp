#include "ChessGameSession.h"

#include "BattleSetupFactory.h"
#include "ChessBattlePlanner.h"
#include "ChessProgressionRules.h"
#include "ChessRewardRules.h"
#include "ChessRuntimeConstants.h"
#include "HeadlessBattleRunner.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <stdexcept>
#include <utility>

namespace KysChess
{
namespace
{

std::string difficultyId(Difficulty difficulty)
{
    switch (difficulty)
    {
    case Difficulty::Easy: return "easy";
    case Difficulty::Normal: return "normal";
    case Difficulty::Hard: return "hard";
    }
    std::unreachable();
}

ChessLegalActionDescriptor selectionAction(
    ChessActionType type,
    int minimumSelection,
    int maximumSelection)
{
    ChessLegalActionDescriptor descriptor;
    descriptor.type = type;
    descriptor.minimumSelection = minimumSelection;
    descriptor.maximumSelection = maximumSelection;
    return descriptor;
}

}

struct ChessGameSession::PendingTransition
{
    PendingTransition(
        ChessSessionPhase sourcePhase,
        ChessAction acceptedAction,
        ChessSha256 sourceStateHash,
        std::vector<ChessSemanticEvent> semanticEvents,
        Battle::BattleRuntimeSessionCreationResult creation,
        bool retainBattleReportEvents)
        : phase(sourcePhase),
          action(std::move(acceptedAction)),
          preStateHash(sourceStateHash),
          events(std::move(semanticEvents)),
          initialization(std::move(creation.initialization)),
          runtime(std::make_shared<Battle::BattleRuntimeSession>(std::move(creation.session))),
          collector(retainBattleReportEvents)
    {
        collector.consumeInitialization(initialization, *runtime);
    }

    ChessSessionPhase phase{};
    ChessAction action;
    ChessSha256 preStateHash{};
    std::vector<ChessSemanticEvent> events;
    Battle::BattleInitializationResult initialization;
    std::shared_ptr<Battle::BattleRuntimeSession> runtime;
    BattleReportCollector collector;
    std::vector<Battle::BattleDigestEvent> digestEvents;
    Battle::BattlePresentationFrame recycledFrame;
};

ChessReplayHeader ChessGameSession::makeReplayHeader(
    const ChessGameContent& content,
    std::uint64_t rootSeed,
    const ChessSessionOptions& options)
{
    ChessReplayHeader header;
    header.gameVersion = content.gameVersion();
    header.difficulty = difficultyId(content.difficulty());
    header.rootSeed = rootSeed;
    header.talent = options.talent.value_or(content.balance().defaultTalent);
    if (!content.balance().allowsTalent(header.talent)) throw std::invalid_argument("難度不允許此天賦");
    header.options = options;
    header.options.talent = header.talent;
    header.options.battleFrameLimit = kChessBattleFrameLimit;
    header.contentFingerprint = content.contentFingerprint();
    return header;
}

ChessGameSession::ChessGameSession(
    std::shared_ptr<const ChessGameContent> content,
    std::uint64_t rootSeed,
    ChessSessionOptions options,
    ChessSessionExecutionMode executionMode)
    : ChessGameSession(std::move(content), rootSeed, options, executionMode, PreparedChessBattleKind::Campaign)
{
}

ChessGameSession::ChessGameSession(
    std::shared_ptr<const ChessGameContent> content,
    std::uint64_t rootSeed,
    ChessSessionOptions options,
    ChessSessionExecutionMode executionMode,
    PreparedChessBattleKind kind)
    : content_(std::move(content)),
      random_(rootSeed),
      journal_(makeReplayHeader(*content_, rootSeed, options)),
      executionMode_(executionMode)
{
    state_.difficulty = content_->difficulty();
    state_.talent = journal_.header().talent;
    state_.money = content_->balance().initialMoney;
    state_.options = journal_.header().options;
    state_.campaignComplete = content_->balance().totalFights <= 0;
    if (kind == PreparedChessBattleKind::Standalone) return;

    std::vector<ChessSemanticEvent> initialEvents;
    if (state_.talent == ChessTalentId::Backbone)
    {
        ChessRewardRules::enqueueBackboneOpeningChoice(state_, *content_, initialEvents);
        return;
    }
    ChessManagementRules::initializeShop(state_, *content_, random_);
    if (state_.talent == ChessTalentId::Gambler)
    {
        const auto& talent = content_->balance().talent(state_.talent);
        ChessRewardRules::enqueueForcedBan(state_, *content_, talent.openingBans,
            talent.banMaxTier, initialEvents, talent.banMinTier);
    }
    if (state_.talent == ChessTalentId::Alliance)
    {
        ChessRewardRules::enqueueTalentComboChoice(state_, *content_, initialEvents);
    }
}

std::unique_ptr<ChessGameSession> ChessGameSession::createStandaloneBattle(
    std::shared_ptr<const ChessGameContent> content,
    std::uint64_t rootSeed,
    PreparedChessBattle preparedBattle,
    ChessSessionOptions options)
{
    assert(preparedBattle.kind == PreparedChessBattleKind::Standalone);
    assert(preparedBattle.chosenMapId >= 0);
    auto session = std::unique_ptr<ChessGameSession>(new ChessGameSession(
        std::move(content),
        rootSeed,
        options,
        ChessSessionExecutionMode::Full,
        PreparedChessBattleKind::Standalone));
    session->state_.phase = ChessSessionPhase::BattlePreparation;
    session->state_.preparedBattle = std::move(preparedBattle);
    session->state_.obtainedNeigongIds = session->state_.preparedBattle->obtainedNeigongIdsByTeam[0];
    session->replayExportEnabled_ = false;
    return session;
}

ChessGameSession::~ChessGameSession() = default;

bool ChessGameSession::isStableDecisionBoundary() const
{
    assert((pendingTransition_ != nullptr)
        == (state_.phase == ChessSessionPhase::BattleResolution));
    return pendingTransition_ == nullptr;
}

bool ChessGameSession::isPostBattleAutosavePoint(ChessSessionPhase previousPhase) const
{
    if (!isStableDecisionBoundary()
        || state_.phase != ChessSessionPhase::Management
        || state_.lastBattleOutcome == Battle::BattleOutcome::InProgress
        || (lastBattlePrepared_ && lastBattlePrepared_->kind == PreparedChessBattleKind::Standalone))
    {
        return false;
    }
    // Opening talents also use reward selection; auto-save only when returning to management from post-battle rewards.
    return previousPhase == ChessSessionPhase::BattlePreparation
        || previousPhase == ChessSessionPhase::RewardChoice;
}

const Battle::BattleInitializationResult* ChessGameSession::pendingBattleInitialization() const
{
    return pendingTransition_ ? &pendingTransition_->initialization : nullptr;
}

const Battle::BattleRuntimeSession* ChessGameSession::pendingBattleRuntime() const
{
    return pendingTransition_ ? pendingTransition_->runtime.get() : nullptr;
}

const Battle::BattleRuntimeSession* ChessGameSession::presentationBattleRuntime() const
{
    return pendingTransition_ ? pendingTransition_->runtime.get() : lastBattleRuntime_.get();
}

void ChessGameSession::discardPendingTransition()
{
    pendingTransition_.reset();
}

void ChessGameSession::replaceWith(ChessGameSession&& other)
{
    content_ = std::move(other.content_);
    state_ = std::move(other.state_);
    random_ = std::move(other.random_);
    journal_ = std::move(other.journal_);
    lastBattleResult_ = std::move(other.lastBattleResult_);
    lastBattleRuntime_ = std::move(other.lastBattleRuntime_);
    lastBattlePrepared_ = std::move(other.lastBattlePrepared_);
    pendingTransition_ = std::move(other.pendingTransition_);
    replayExportEnabled_ = other.replayExportEnabled_;
}

ChessGameplayObservation ChessGameSession::observe() const
{
    ChessGameplayObservation observation;
    observation.phase = state_.phase;
    observation.difficulty = content_->difficulty();
    observation.options = state_.options;
    observation.talent = state_.talent;
    observation.selectedTalentComboId = state_.selectedTalentComboId;
    observation.backboneConvertedRoleId = state_.backboneConvertedRoleId;
    observation.shopGuarantees = state_.shopGuarantees;
    observation.lateBloomerSelectionUsed = state_.lateBloomerSelectionUsed;
    observation.evolutionWins = content_->balance().talent(state_.talent).evolutionWins;
    observation.remainingVictoryBattles = ChessProgressionRules::remainingVictoryBattles(state_, *content_);
    observation.lateBloomerReminder = ChessProgressionRules::lateBloomerReminder(state_, *content_);
    observation.talentName = chessTalentName(state_.talent);
    const auto& talent = content_->balance().talent(state_.talent);
    observation.talentDescription = chessTalentDescription(content_->balance(), state_.talent);
    observation.talentHasLegendaryShop = talent.legendaryShop;
    observation.luckChancePerStack = talent.luckChancePerStack;
    observation.luckStackCap = talent.luckStackCap;
    const auto nextReward = [&](const auto& rewards) -> std::optional<BalanceConfig::PlayerEquipmentReward> {
        for (const auto& reward : rewards) if (reward.fight > state_.fight) return reward;
        return std::nullopt;
    };
    observation.nextBasicEquipmentReward = nextReward(content_->balance().playerEquipmentRewards);
    if (const auto extra = content_->balance().talentEquipmentRewards.find(state_.talent);
        extra != content_->balance().talentEquipmentRewards.end())
        observation.nextTalentEquipmentReward = nextReward(extra->second);
    observation.money = state_.money;
    observation.interestGold = ChessProgressionRules::interestGold(state_, *content_);
    observation.nextInterestThreshold = ChessProgressionRules::nextInterestThreshold(state_, *content_);
    observation.maximumInterestGold = content_->balance().interestMax;
    observation.projectedBaseVictoryGold = ChessProgressionRules::baseVictoryGold(state_, *content_);
    observation.projectedVictoryIncome = ChessProgressionRules::projectedVictoryIncome(state_, *content_);
    observation.experience = state_.experience;
    observation.experienceForNextLevel = ChessManagementRules::experienceForNextLevel(state_, *content_);
    observation.level = state_.level;
    observation.maximumDeployment = ChessManagementRules::maximumDeployment(state_, *content_);
    observation.baseDeployment = ChessManagementRules::maximumDeploymentAtLevel(*content_, state_.level);
    observation.deploymentBonus = observation.maximumDeployment - observation.baseDeployment;
    observation.deployedCount = static_cast<int>(std::ranges::count_if(state_.roster, [](const auto& entry) { return entry.second.deployed; }));
    observation.deploymentOverflow = std::max(0, observation.deployedCount - observation.maximumDeployment);
    observation.deploymentBonusSources = ChessManagementRules::deploymentBonusSources(state_, *content_);
    const auto readiness = ChessManagementRules::deploymentReadiness(state_, *content_);
    if (readiness != ChessRuleErrorCode::None) observation.deploymentReadinessReason = errorDescription(readiness);
    observation.maximumBanCount = ChessManagementRules::maximumBanCount(state_, *content_);
    observation.fight = state_.fight;
    observation.campaignComplete = state_.campaignComplete;
    observation.shopLocked = state_.shopLocked;
    observation.freeShopRefreshAvailable = state_.freeShopRefreshAvailable;
    observation.freeShopRefreshGrantedFight = state_.freeShopRefreshGrantedFight;
    observation.shop = state_.shop;
    for (const auto& [id, piece] : state_.roster)
    {
        observation.roster.push_back(piece);
    }
    observation.formationSlots = state_.formationSlots;
    for (const auto& [id, equipment] : state_.equipmentInventory)
    {
        observation.equipmentInventory.push_back(equipment);
    }
    observation.bans.assign(state_.bannedRoleIds.begin(), state_.bannedRoleIds.end());
    observation.seenRoles.assign(state_.seenRoleIds.begin(), state_.seenRoleIds.end());
    observation.obtainedNeigongIds.assign(
        state_.obtainedNeigongIds.begin(),
        state_.obtainedNeigongIds.end());
    observation.completedChallengeNames.assign(
        state_.completedChallengeNames.begin(),
        state_.completedChallengeNames.end());
    const auto comboProgresses = evaluateChessComboProgresses(state_, *content_);
    assert(comboProgresses.size() == content_->combos().size());
    observation.combos.reserve(comboProgresses.size());
    for (std::size_t index = 0; index < comboProgresses.size(); ++index)
    {
        const auto& combo = content_->combos()[index];
        if (combo.isNpcOnly) continue;
        const auto& progress = comboProgresses[index];
        observation.combos.push_back({
            combo.id,
            progress.physicalCount,
            progress.effectiveCount,
            progress.activeThresholdIndex,
            progress.nextThresholdIndex,
            progress.contributions,
            progress.requiredCounts,
        });
    }
    observation.preparedBattle = state_.preparedBattle;
    if (!state_.pendingRewards.empty())
    {
        observation.pendingReward = state_.pendingRewards.front();
    }
    observation.lastBattleOutcome = state_.lastBattleOutcome;
    observation.lastBattleEndFrame = state_.lastBattleEndFrame;
    observation.lastBattleDigest = state_.lastBattleDigest;
    observation.stateHash = chessStateHash(state_, random_);
    return observation;
}

std::vector<ChessLegalActionDescriptor> ChessGameSession::legalActions() const
{
    if (state_.phase == ChessSessionPhase::Complete)
    {
        return {};
    }
    if (state_.phase == ChessSessionPhase::BattlePreparation)
    {
        std::vector<ChessLegalActionDescriptor> result;
        assert(state_.preparedBattle);
        if (state_.preparedBattle->chosenMapId < 0
            && !state_.preparedBattle->mapCandidates.empty())
        {
            auto choose = selectionAction(ChessActionType::ChooseMap, 1, 1);
            choose.candidateIds = state_.preparedBattle->mapCandidates;
            result.push_back(std::move(choose));
        }
        if (state_.options.positionSwapEnabled)
        {
            auto swap = selectionAction(ChessActionType::SwapPositions, 2, 2);
            for (const auto& unit : state_.preparedBattle->units)
            {
                if (unit.team == 0)
                {
                    swap.candidateIds.push_back(unit.unitId);
                }
            }
            result.push_back(std::move(swap));
        }
        if (validateAction({ChessActionType::StartBattle}) == ChessRuleErrorCode::None)
        {
            result.push_back({ChessActionType::StartBattle});
        }
        return result;
    }
    if (state_.phase == ChessSessionPhase::RewardChoice)
    {
        assert(!state_.pendingRewards.empty());
        const auto& pending = state_.pendingRewards.front();
        if (pending.kind == ChessRewardKind::ForcedBan)
        {
            auto ban = selectionAction(ChessActionType::AddBan, 1, 1);
            for (const auto& option : pending.options)
            {
                ChessAction action;
                action.type = ChessActionType::AddBan;
                action.roleId = option.value;
                if (validateAction(action) == ChessRuleErrorCode::None)
                {
                    ban.candidateIds.push_back(option.value);
                }
            }
            return {std::move(ban), {ChessActionType::SkipForcedBans}};
        }
        auto choose = selectionAction(ChessActionType::ChooseReward, 1, 1);
        for (const auto& option : pending.options)
        {
            ChessAction action;
            action.type = ChessActionType::ChooseReward;
            action.rewardId = option.id;
            if (validateAction(action) == ChessRuleErrorCode::None)
            {
                choose.candidateStableIds.push_back(option.id);
            }
        }
        return {std::move(choose)};
    }
    if (state_.phase != ChessSessionPhase::Management)
    {
        return {};
    }
    std::vector<ChessLegalActionDescriptor> result;
    ChessAction action;
    action.type = ChessActionType::RefreshShop;
    if (validateAction(action) == ChessRuleErrorCode::None)
    {
        result.push_back({ChessActionType::RefreshShop});
    }
    result.push_back({ChessActionType::SetShopLocked});
    auto buy = selectionAction(ChessActionType::BuyShopSlot, 1, 1);
    for (int slot = 0; slot < static_cast<int>(state_.shop.size()); ++slot)
    {
        action = {};
        action.type = ChessActionType::BuyShopSlot;
        action.shopSlot = slot;
        if (validateAction(action) == ChessRuleErrorCode::None)
        {
            buy.candidateIds.push_back(slot);
        }
    }
    if (!buy.candidateIds.empty())
    {
        result.push_back(std::move(buy));
    }
    auto sell = selectionAction(ChessActionType::SellChess, 1, 1);
    auto lateBloomer = selectionAction(ChessActionType::ChooseLateBloomer, 1, 1);
    auto deployment = selectionAction(
        ChessActionType::SetDeployment,
        0,
        kChessFormationSlotCount);
    for (const auto& [id, piece] : state_.roster)
    {
        sell.candidateIds.push_back(id);
        if (state_.talent == ChessTalentId::LateBloomer && !state_.lateBloomerSelectionUsed)
            lateBloomer.candidateIds.push_back(id);
        deployment.candidateIds.push_back(id);
    }
    if (!sell.candidateIds.empty())
    {
        result.push_back(std::move(sell));
    }
    result.push_back(std::move(deployment));
    if (!lateBloomer.candidateIds.empty()) result.push_back(std::move(lateBloomer));
    result.push_back({ChessActionType::SetFormation, {}, {}, kChessFormationSlotCount, kChessFormationSlotCount});
    if (state_.bannedRoleIds.size()
        < static_cast<std::size_t>(ChessManagementRules::maximumBanCount(state_, *content_)))
    {
        auto ban = selectionAction(ChessActionType::AddBan, 1, 1);
        for (const int roleId : state_.seenRoleIds)
        {
            action = {};
            action.type = ChessActionType::AddBan;
            action.roleId = roleId;
            if (validateAction(action) == ChessRuleErrorCode::None)
            {
                ban.candidateIds.push_back(roleId);
            }
        }
        if (!ban.candidateIds.empty())
        {
            result.push_back(std::move(ban));
        }
    }
    result.push_back({ChessActionType::SetPositionSwapEnabled});
    action = {};
    action.type = ChessActionType::RerollEnemySeed;
    if (validateAction(action) == ChessRuleErrorCode::None)
    {
        result.push_back({ChessActionType::RerollEnemySeed});
    }
    if (!state_.equipmentInventory.empty() && !state_.roster.empty())
    {
        auto equip = selectionAction(ChessActionType::Equip, 1, 1);
        std::vector<int> assigned;
        for (const auto& [id, equipment] : state_.equipmentInventory)
        {
            if (equipment.assignedChessInstanceId < 0)
            {
                equip.candidateIds.push_back(id);
            }
            else
            {
                assigned.push_back(id);
            }
        }
        equip.candidateIds.insert(equip.candidateIds.end(), assigned.begin(), assigned.end());
        result.push_back(std::move(equip));
    }
    if (ChessManagementRules::legendaryShopUnlocked(state_, *content_))
    {
        auto legendary = selectionAction(
            ChessActionType::BuyLegendaryEquipment,
            1,
            1);
        for (const auto& equipment : content_->equipment())
        {
            if (equipment.tier == 4)
            {
                action = {};
                action.type = ChessActionType::BuyLegendaryEquipment;
                action.itemId = equipment.itemId;
                if (validateAction(action) == ChessRuleErrorCode::None)
                {
                    legendary.candidateIds.push_back(equipment.itemId);
                }
            }
        }
        if (!legendary.candidateIds.empty())
        {
            result.push_back(std::move(legendary));
        }
    }
    action = {};
    action.type = ChessActionType::BuyExp;
    if (validateAction(action) == ChessRuleErrorCode::None)
    {
        result.push_back({ChessActionType::BuyExp});
    }
    const int deployed = static_cast<int>(std::ranges::count_if(state_.roster, [](const auto& entry) {
        return entry.second.deployed;
    }));
    if (deployed > 0)
    {
        if (!state_.campaignComplete)
        {
            action = {};
            action.type = ChessActionType::PrepareBattle;
            if (validateAction(action) == ChessRuleErrorCode::None)
            {
                result.push_back({ChessActionType::PrepareBattle});
            }
        }
        auto challenge = selectionAction(ChessActionType::StartChallenge, 1, 1);
        for (const auto& definition : content_->balance().challenges)
        {
            action = {};
            action.type = ChessActionType::StartChallenge;
            action.challengeName = definition.name;
            if (validateAction(action) == ChessRuleErrorCode::None)
            {
                challenge.candidateStableIds.push_back(definition.name);
            }
        }
        if (!challenge.candidateStableIds.empty())
        {
            result.push_back(std::move(challenge));
        }
    }
    if (state_.campaignComplete)
    {
        result.push_back({ChessActionType::FinishRun});
    }
    return result;
}

std::string ChessGameSession::errorDescription(ChessRuleErrorCode error)
{
    switch (error)
    {
    case ChessRuleErrorCode::None: return {};
    case ChessRuleErrorCode::WrongPhase: return "目前階段不允許此操作";
    case ChessRuleErrorCode::TransitionPending: return "自動流程尚未完成";
    case ChessRuleErrorCode::UnsupportedAction: return "尚未支援此操作";
    case ChessRuleErrorCode::InvalidShopSlot: return "商店欄位不存在";
    case ChessRuleErrorCode::EmptyShopSlot: return "商店欄位已售出";
    case ChessRuleErrorCode::InsufficientGold: return "金幣不足";
    case ChessRuleErrorCode::BenchFull: return "備戰區已滿";
    case ChessRuleErrorCode::UnknownChessInstance: return "棋子實例不存在";
    case ChessRuleErrorCode::DuplicateIdentifier: return "識別碼重複";
    case ChessRuleErrorCode::DeploymentLimitExceeded: return "出戰人數超過上限；恢復羈絆或減少出戰人數後即可開戰";
    case ChessRuleErrorCode::MaximumLevel: return "已達最高等級";
    case ChessRuleErrorCode::InvalidRole: return "角色資料不存在";
    case ChessRuleErrorCode::BanLimitReached: return "禁棋數量已達上限";
    case ChessRuleErrorCode::RoleNotSeen: return "尚未遇過此角色";
    case ChessRuleErrorCode::RoleAlreadyBanned: return "此角色已被禁用";
    case ChessRuleErrorCode::DeploymentRequired: return "出戰人數不足";
    case ChessRuleErrorCode::InvalidMap: return "沒有可容納目前陣容的有效戰場";
    case ChessRuleErrorCode::InvalidSwap: return "佈陣交換無效";
    case ChessRuleErrorCode::UnknownEquipmentInstance: return "裝備實例不存在";
    case ChessRuleErrorCode::InvalidEquipment: return "裝備資料不存在";
    case ChessRuleErrorCode::EquipmentTypeMismatch: return "裝備類型不符";
    case ChessRuleErrorCode::LegendaryShopLocked: return "神兵商店尚未開放";
    case ChessRuleErrorCode::InvalidReward: return "獎勵選項不存在";
    case ChessRuleErrorCode::UnknownChallenge: return "遠征挑戰不存在";
    case ChessRuleErrorCode::ChallengeAlreadyPending: return "已有遠征挑戰待處理";
    case ChessRuleErrorCode::CampaignAlreadyComplete: return "主線戰役已通關";
    case ChessRuleErrorCode::CampaignNotComplete: return "尚未通關，不能結束本局";
    case ChessRuleErrorCode::NoPreparedBattle: return "尚未準備戰鬥";
    case ChessRuleErrorCode::InvalidFormation: return "陣形必須完整且只包含目前出戰棋子";
    case ChessRuleErrorCode::TalentSelectionUnavailable: return "只有晚成可選擇培養對象，且每局只能選擇一次";
    }
    std::unreachable();
}

ChessRuleErrorCode ChessGameSession::validateAction(const ChessAction& action) const
{
    if (state_.phase == ChessSessionPhase::Management)
    {
        if (action.type == ChessActionType::PrepareBattle)
        {
            if (state_.campaignComplete)
            {
                return ChessRuleErrorCode::CampaignAlreadyComplete;
            }
            const auto readiness = ChessManagementRules::deploymentReadiness(state_, *content_);
            if (readiness != ChessRuleErrorCode::None) return readiness;
            return ChessBattlePlanner::fittingMaps(state_, *content_).empty()
                ? ChessRuleErrorCode::InvalidMap : ChessRuleErrorCode::None;
        }
        if (action.type == ChessActionType::StartChallenge)
        {
            const auto readiness = ChessManagementRules::deploymentReadiness(state_, *content_);
            if (readiness != ChessRuleErrorCode::None) return readiness;
            const auto challenge = std::ranges::find(
                content_->balance().challenges,
                action.challengeName,
                &BalanceConfig::ChallengeDef::name);
            if (challenge == content_->balance().challenges.end()) return ChessRuleErrorCode::UnknownChallenge;
            return ChessBattlePlanner::fittingMaps(state_, *content_, &*challenge).empty()
                ? ChessRuleErrorCode::InvalidMap : ChessRuleErrorCode::None;
        }
        if (action.type == ChessActionType::FinishRun)
        {
            return state_.campaignComplete
                ? ChessRuleErrorCode::None
                : ChessRuleErrorCode::CampaignNotComplete;
        }
        return ChessManagementRules::validate(state_, *content_, action);
    }
    if (state_.phase == ChessSessionPhase::BattlePreparation)
    {
        if (!state_.preparedBattle)
        {
            return ChessRuleErrorCode::NoPreparedBattle;
        }
        if (action.type == ChessActionType::ChooseMap)
        {
            return state_.preparedBattle->chosenMapId < 0
                && !state_.preparedBattle->mapCandidates.empty()
                && std::ranges::contains(state_.preparedBattle->mapCandidates, action.mapId)
                && BattleSetupFactory::mapCanFit(*content_, action.mapId,
                    BattleSetupFactory::requiredFormationSlots(*state_.preparedBattle, 0),
                    BattleSetupFactory::requiredFormationSlots(*state_.preparedBattle, 1))
                ? ChessRuleErrorCode::None
                : ChessRuleErrorCode::InvalidMap;
        }
        if (action.type == ChessActionType::SwapPositions)
        {
            if (!state_.options.positionSwapEnabled || action.chessInstanceId == action.targetChessInstanceId)
            {
                return ChessRuleErrorCode::InvalidSwap;
            }
            const auto first = std::ranges::find(
                state_.preparedBattle->units,
                action.chessInstanceId,
                &PreparedChessBattleUnit::unitId);
            const auto second = std::ranges::find(
                state_.preparedBattle->units,
                action.targetChessInstanceId,
                &PreparedChessBattleUnit::unitId);
            return first != state_.preparedBattle->units.end()
                && second != state_.preparedBattle->units.end()
                && first->team == 0
                && second->team == 0
                ? ChessRuleErrorCode::None
                : ChessRuleErrorCode::InvalidSwap;
        }
        if (action.type == ChessActionType::StartBattle)
        {
            if (action.surrenderFrame
                && (*action.surrenderFrame < 0 || *action.surrenderFrame >= kChessBattleFrameLimit))
            {
                return ChessRuleErrorCode::UnsupportedAction;
            }
            return ChessBattlePlanner::preparedRosterIsReady(state_, *content_)
                && ChessBattlePlanner::chosenMapFits(*state_.preparedBattle, *content_)
                ? ChessRuleErrorCode::None
                : ChessRuleErrorCode::InvalidMap;
        }
        return ChessRuleErrorCode::UnsupportedAction;
    }
    if (state_.phase == ChessSessionPhase::RewardChoice)
    {
        if (!state_.pendingRewards.empty()
            && state_.pendingRewards.front().kind == ChessRewardKind::ForcedBan)
        {
            return ChessManagementRules::validate(state_, *content_, action);
        }
        return ChessRewardRules::validate(state_, *content_, action);
    }
    return ChessRuleErrorCode::WrongPhase;
}

void ChessGameSession::applyAction(
    const ChessAction& action,
    std::vector<ChessSemanticEvent>& events)
{
    if (state_.phase == ChessSessionPhase::Management)
    {
        if (action.type == ChessActionType::PrepareBattle)
        {
            state_.preparedBattle = ChessBattlePlanner::prepareCampaign(state_, *content_, random_);
            state_.phase = ChessSessionPhase::BattlePreparation;
            events.push_back({ChessSemanticEventType::BattlePrepared, {}, {}, {}, state_.preparedBattle->stableBattleId});
            return;
        }
        if (action.type == ChessActionType::StartChallenge)
        {
            const auto found = std::ranges::find(
                content_->balance().challenges,
                action.challengeName,
                &BalanceConfig::ChallengeDef::name);
            state_.preparedBattle = ChessBattlePlanner::prepareChallenge(
                state_, *content_, random_, *found);
            state_.phase = ChessSessionPhase::BattlePreparation;
            events.push_back({ChessSemanticEventType::BattlePrepared, {}, {}, {}, action.challengeName});
            return;
        }
        if (action.type == ChessActionType::FinishRun)
        {
            state_.phase = ChessSessionPhase::Complete;
            events.push_back({ChessSemanticEventType::RunFinished});
            return;
        }
        ChessManagementRules::apply(state_, *content_, random_, action, events);
        return;
    }
    if (state_.phase == ChessSessionPhase::BattlePreparation)
    {
        if (action.type == ChessActionType::ChooseMap)
        {
            state_.preparedBattle->chosenMapId = action.mapId;
            BattleSetupFactory::populateBaseFormation(*state_.preparedBattle, *content_);
            events.push_back({ChessSemanticEventType::MapChosen, action.mapId});
            return;
        }
        if (action.type == ChessActionType::SwapPositions)
        {
            state_.preparedBattle->formationSwaps.emplace_back(
                action.chessInstanceId,
                action.targetChessInstanceId);
            events.push_back({
                ChessSemanticEventType::FormationSwapped,
                action.chessInstanceId,
                action.targetChessInstanceId,
            });
            return;
        }
        assert(action.type == ChessActionType::StartBattle);
        std::unreachable();
    }
    if (state_.phase == ChessSessionPhase::RewardChoice)
    {
        if (state_.pendingRewards.front().kind == ChessRewardKind::ForcedBan)
        {
            ChessManagementRules::apply(state_, *content_, random_, action, events);
        }
        else
        {
            ChessRewardRules::apply(state_, *content_, random_, action, events);
        }
        return;
    }
    std::unreachable();
}

ChessActionResult ChessGameSession::finalizeAction(
    ChessSessionPhase phase,
    const ChessAction& action,
    const ChessSha256& preStateHash,
    std::vector<ChessSemanticEvent> events)
{
    ChessActionResult result;
    result.accepted = true;
    result.events = std::move(events);
    const auto postStateHash = chessStateHash(state_, random_);
    const auto eventHash = chessEventHash(result.events);
    const auto rngDigest = chessRngDigest(random_);
    const auto& record = journal_.append(
        phase,
        action,
        preStateHash,
        postStateHash,
        eventHash,
        rngDigest);
    result.replaySequence = journal_.decisions().size();
    result.evidenceHash = record.evidenceHash;
    return result;
}

ChessActionResult ChessGameSession::beginAction(const ChessAction& action)
{
    ChessActionResult result;
    const auto preStateHash = chessStateHash(state_, random_);
    if (pendingTransition_)
    {
        result.error = ChessRuleErrorCode::TransitionPending;
        result.description = errorDescription(result.error);
        result.evidenceHash = journal_.evidenceHash();
        return result;
    }
    result.error = validateAction(action);
    if (result.error != ChessRuleErrorCode::None)
    {
        result.description = errorDescription(result.error);
        result.evidenceHash = journal_.evidenceHash();
        return result;
    }

    const auto phase = state_.phase;
    std::vector<ChessSemanticEvent> events;
    if (action.type != ChessActionType::StartBattle)
    {
        applyAction(action, events);
        return finalizeAction(phase, action, preStateHash, std::move(events));
    }

    assert(state_.preparedBattle);
    lastBattlePrepared_ = state_.preparedBattle;
    state_.phase = ChessSessionPhase::BattleResolution;
    events.push_back({ChessSemanticEventType::BattleStarted, {}, {}, {}, state_.preparedBattle->stableBattleId});
    auto input = BattleSetupFactory::build(
        *state_.preparedBattle,
        *content_,
        kChessBattleFrameLimit);
    auto creation = Battle::BattleRuntimeSession::createInitialized(std::move(input));
    pendingTransition_ = std::make_unique<PendingTransition>(
        phase,
        action,
        preStateHash,
        std::move(events),
        std::move(creation),
        executionMode_ == ChessSessionExecutionMode::Full);
    result.accepted = true;
    result.transitionPending = true;
    result.evidenceHash = journal_.evidenceHash();
    return result;
}

ChessAutomaticAdvanceResult ChessGameSession::advanceAutomatic(int frameBudget)
{
    assert(frameBudget > 0);
    ChessAutomaticAdvanceResult result;
    if (!pendingTransition_)
    {
        return result;
    }

    while (result.framesAdvanced < frameBudget
        && !pendingTransition_->runtime->runtime().result.ended)
    {
        const bool surrender = pendingTransition_->action.surrenderFrame
            == pendingTransition_->runtime->runtime().movement.frame;
        auto frame = surrender
            ? pendingTransition_->runtime->surrender()
            : executionMode_ == ChessSessionExecutionMode::Full
                ? pendingTransition_->runtime->runFrame()
                : pendingTransition_->runtime->runFrame(std::move(pendingTransition_->recycledFrame));
        pendingTransition_->collector.consumeFrame(frame, *pendingTransition_->runtime);
        auto digest = Battle::battleDigestEvents(frame);
        pendingTransition_->digestEvents.insert(
            pendingTransition_->digestEvents.end(),
            digest.begin(),
            digest.end());
        if (executionMode_ == ChessSessionExecutionMode::Full)
        {
            result.frames.push_back(std::move(frame));
        }
        else
        {
            pendingTransition_->recycledFrame = std::move(frame);
        }
        if (!surrender) ++result.framesAdvanced;
    }
    if (!pendingTransition_->runtime->runtime().result.ended)
    {
        return result;
    }

    auto battle = std::make_shared<HeadlessBattleResult>();
    battle->initialization = pendingTransition_->initialization;
    battle->digestEvents = std::move(pendingTransition_->digestEvents);
    battle->report = pendingTransition_->collector.report();
    battle->summary = BattleSummaryBuilder::build(
        *pendingTransition_->runtime,
        battle->report);
    battle->finalRuntime = pendingTransition_->runtime->runtime();
    battle->digest = HeadlessBattleRunner::digest(*battle);
    ChessProgressionRules::applyBattleResult(
        state_,
        *content_,
        random_,
        *battle,
        pendingTransition_->events);
    lastBattleResult_ = std::move(battle);
    lastBattleRuntime_ = pendingTransition_->runtime;

    const auto phase = pendingTransition_->phase;
    auto action = std::move(pendingTransition_->action);
    const auto preStateHash = pendingTransition_->preStateHash;
    auto events = std::move(pendingTransition_->events);
    pendingTransition_.reset();
    result.completedAction = finalizeAction(
        phase,
        action,
        preStateHash,
        std::move(events));
    return result;
}

ChessAutomaticAdvanceResult ChessGameSession::surrenderBattle()
{
    assert(pendingTransition_);
    assert(!pendingTransition_->runtime->runtime().result.ended);
    pendingTransition_->action.surrenderFrame = pendingTransition_->runtime->runtime().movement.frame;
    return advanceAutomatic(1);
}

ChessActionResult ChessGameSession::submitAndDrain(const ChessAction& action)
{
    auto result = beginAction(action);
    if (!result.transitionPending)
    {
        return result;
    }
    for (;;)
    {
        auto advance = advanceAutomatic(std::numeric_limits<int>::max());
        if (advance.completedAction)
        {
            return std::move(*advance.completedAction);
        }
    }
}

void ChessGameSession::grantUnjournaledCheatMoney(int amount)
{
    assert(isStableDecisionBoundary());
    assert(amount > 0);
    assert(state_.money <= std::numeric_limits<int>::max() - amount);
    state_.money += amount;
}

std::optional<ChessReplay> ChessGameSession::exportReplay() const
{
    if (!replayExportEnabled_ || !isStableDecisionBoundary())
    {
        return std::nullopt;
    }
    return journal_.exportReplay(state_, chessStateHash(state_, random_));
}

}
