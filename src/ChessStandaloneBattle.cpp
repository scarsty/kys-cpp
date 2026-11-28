#include "ChessStandaloneBattle.h"

#include "BattleSetupFactory.h"
#include "ChessBattleMapCatalog.h"
#include "ChessPvp.h"

#include <algorithm>
#include <climits>
#include <format>

namespace KysChess
{
namespace
{

bool validatePiece(
    const ChessStandaloneBattlePiece& piece,
    const ChessGameContent& content,
    std::string_view team,
    int index,
    std::string& error)
{
    const auto* role = content.role(piece.roleId);
    if (!role)
    {
        error = std::format("{}第{}名角色 ID {} 不存在", team, index + 1, piece.roleId);
        return false;
    }
    if (piece.tier && *piece.tier != role->Cost
        && (!content.balance().allowsTalent(ChessTalentId::Backbone)
            || *piece.tier != content.effectiveTier(piece.roleId, piece.roleId)
            || !content.balance().talent(ChessTalentId::Backbone).canConvertTier(role->Cost)
            || !std::ranges::contains(content.poolRoleIds(), piece.roleId)))
    {
        error = std::format("{}第{}名角色費用 {} 無效", team, index + 1, *piece.tier);
        return false;
    }
    if (piece.star < 1 || piece.star > 4)
    {
        error = std::format("{}第{}名角色星級 {} 無效", team, index + 1, piece.star);
        return false;
    }
    if (piece.amplifiedGrowthPercent < 0 || piece.amplifiedGrowthPercent > kChessMaximumGrowthAmplificationPercent || piece.openingMp < 0 || piece.openingStatusShield < 0
        || piece.openingStrengthening.attackCharges < 0 || piece.openingStrengthening.defenseCharges < 0
        || piece.openingStrengthening.damagePercent < 0 || piece.openingStrengthening.damagePercent > 100
        || ((piece.openingStrengthening.attackCharges > 0 || piece.openingStrengthening.defenseCharges > 0)
            && piece.openingStrengthening.damagePercent == 0)
        || (piece.lethalRecovery && (piece.lethalRecovery->chancePercent < 0
            || piece.lethalRecovery->chancePercent > 100 || piece.lethalRecovery->survivalHp < 1
            || piece.lethalRecovery->invincibleFrames < 0 || piece.lethalRecovery->used)))
    {
        error = std::format("{}第{}名角色天賦戰鬥資料無效", team, index + 1);
        return false;
    }
    for (const int itemId : {piece.weaponItemId, piece.armorItemId})
    {
        if (itemId >= 0 && !content.item(itemId))
        {
            error = std::format("{}第{}名角色裝備 ID {} 不存在", team, index + 1, itemId);
            return false;
        }
    }
    return true;
}

void appendTeam(
    PreparedChessBattle& prepared,
    const ChessGameContent& content,
    const ChessStandaloneBattleTeam& source,
    int team)
{
    for (int index = 0; index < static_cast<int>(source.pieces.size()); ++index)
    {
        const auto& piece = source.pieces[index];
        PreparedChessBattleUnit unit;
        unit.unitId = static_cast<int>(prepared.units.size()) + 1;
        unit.chessInstanceId = piece.chessInstanceId;
        unit.roleId = piece.roleId;
        unit.team = team;
        unit.star = piece.star;
        unit.weaponItemId = piece.weaponItemId;
        unit.armorItemId = piece.armorItemId;
        unit.fightsWon = piece.fightsWon;
        unit.amplifiedGrowthPercent = piece.amplifiedGrowthPercent;
        unit.openingMp = piece.openingMp;
        unit.openingStrengthening = piece.openingStrengthening;
        unit.lethalRecovery = piece.lethalRecovery;
        unit.openingStatusShield = piece.openingStatusShield;
        unit.tier = piece.tier.value_or(content.role(piece.roleId)->Cost);
        if (source.formationSlots.empty())
        {
            unit.formationSlot = index;
        }
        else
        {
            const auto slot = std::ranges::find(source.formationSlots, piece.chessInstanceId);
            assert(slot != source.formationSlots.end());
            unit.formationSlot = static_cast<int>(slot - source.formationSlots.begin());
        }
        prepared.units.push_back(std::move(unit));
    }
}

bool validateTeamFormation(
    const ChessStandaloneBattleTeam& team,
    std::string_view name,
    bool limitSequentialFormation,
    std::string& error)
{
    if (team.formationSlots.empty())
    {
        if (limitSequentialFormation && team.pieces.size() > kChessFormationSlotCount)
        {
            error = std::format("{}陣容超過十名棋子", name);
            return false;
        }
        return true;
    }
    if (team.formationSlots.size() != kChessFormationSlotCount)
    {
        error = std::format("{}陣形必須包含十一格", name);
        return false;
    }
    std::set<int> pieceIds;
    for (const auto& piece : team.pieces)
    {
        if (piece.chessInstanceId < 0 || !pieceIds.insert(piece.chessInstanceId).second)
        {
            error = std::format("{}陣形需要唯一的棋子實例 ID", name);
            return false;
        }
    }
    std::set<int> placed;
    for (const int id : team.formationSlots)
    {
        if (id == -1)
        {
            continue;
        }
        if (id < 0 || !pieceIds.contains(id) || !placed.insert(id).second)
        {
            error = std::format("{}陣形包含無效或重複的棋子實例 ID", name);
            return false;
        }
    }
    if (placed != pieceIds)
    {
        error = std::format("{}陣形沒有完整放置所有棋子", name);
        return false;
    }
    return true;
}

}

ChessStandaloneBattleTeam chessStandaloneBattleTeam(
    const ChessPvpComposition& composition)
{
    ChessStandaloneBattleTeam result;
    result.formationSlots = composition.formationSlots;
    result.obtainedNeigongIds = composition.obtainedNeigongIds;
    result.comboModifiers = composition.comboModifiers;
    for (const auto& piece : composition.pieces)
    {
        result.pieces.push_back({
            piece.roleId,
            piece.star,
            piece.weaponItemId,
            piece.armorItemId,
            piece.chessInstanceId,
            piece.fightsWon,
            piece.amplifiedGrowthPercent,
            piece.openingMp,
            piece.openingStrengthening,
            piece.lethalRecovery,
            piece.openingStatusShield,
            piece.tier,
        });
    }
    return result;
}

std::unique_ptr<ChessGameSession> ChessStandaloneBattleBuild::createSession() &&
{
    return ChessGameSession::createStandaloneBattle(
        std::move(content),
        rootSeed,
        std::move(preparedBattle),
        options);
}

std::optional<ChessStandaloneBattleBuild> ChessStandaloneBattle::prepare(
    std::shared_ptr<const ChessGameContent> content,
    const ChessStandaloneBattleRequest& request,
    std::string& error)
{
    error.clear();
    if (!content)
    {
        error = "沒有可用的自走棋規則內容";
        return std::nullopt;
    }
    if (request.teams[0].pieces.empty() || request.teams[1].pieces.empty())
    {
        error = "獨立戰鬥的雙方陣容都不可為空";
        return std::nullopt;
    }

    for (int team = 0; team < 2; ++team)
    {
        const std::string_view teamName = team == 0 ? "我方" : "敵方";
        if (!validateTeamFormation(request.teams[team], teamName, team == 0, error))
        {
            return std::nullopt;
        }
        for (int index = 0; index < static_cast<int>(request.teams[team].pieces.size()); ++index)
        {
            if (!validatePiece(request.teams[team].pieces[index], *content, teamName, index, error))
            {
                return std::nullopt;
            }
        }
    }

    ChessRunRandom random(request.rootSeed);
    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Standalone;
    prepared.layout = request.layout;
    prepared.stableBattleId = request.stableBattleId.empty()
        ? "standalone"
        : request.stableBattleId;
    prepared.preparationCheckpoint = random.checkpointPreparation();
    appendTeam(prepared, *content, request.teams[0], 0);
    appendTeam(prepared, *content, request.teams[1], 1);
    for (int team = 0; team < 2; ++team)
    {
        prepared.obtainedNeigongIdsByTeam[team] = request.teams[team].obtainedNeigongIds;
        prepared.comboModifiersByTeam[team] = request.teams[team].comboModifiers;
    }

    const int allyRequiredSlots = BattleSetupFactory::requiredFormationSlots(prepared, 0);
    const int enemyRequiredSlots = BattleSetupFactory::requiredFormationSlots(prepared, 1);
    if (request.layout == PreparedChessBattleLayout::PvpArena)
    {
        if ((request.mapId && *request.mapId != ChessPvpMapLayout::BattleId)
            || request.teams[0].formationSlots.empty()
            || request.teams[1].formationSlots.empty())
        {
            error = "PvP 競技場需要戰場 133 與雙方完整十一格陣形";
            return std::nullopt;
        }
        std::string layoutError;
        if (!ChessPvpMapLayout::validate(*content, layoutError))
        {
            error = std::move(layoutError);
            return std::nullopt;
        }
        prepared.mapCandidates = {ChessPvpMapLayout::BattleId};
        prepared.chosenMapId = ChessPvpMapLayout::BattleId;
    }
    else if (request.mapId)
    {
        if (!BattleSetupFactory::mapCanFit(
                *content,
                *request.mapId,
                allyRequiredSlots,
                enemyRequiredSlots))
        {
            error = std::format("戰場 ID {} 不存在或無法容納雙方陣容", *request.mapId);
            return std::nullopt;
        }
        prepared.mapCandidates = {*request.mapId};
        prepared.chosenMapId = *request.mapId;
    }
    else
    {
        for (const int mapId : ChessBattleMapCatalog::fittingMapIds(
                 *content,
                 allyRequiredSlots,
                 enemyRequiredSlots))
        {
            if (BattleSetupFactory::mapCanFit(
                    *content,
                    mapId,
                    allyRequiredSlots,
                    enemyRequiredSlots))
            {
                prepared.mapCandidates.push_back(mapId);
            }
        }
        if (prepared.mapCandidates.empty())
        {
            error = "沒有可容納目前陣容的戰場";
            return std::nullopt;
        }
        prepared.chosenMapId = prepared.mapCandidates[random.nextInt(
            ChessRngStream::MapSelection,
            static_cast<int>(prepared.mapCandidates.size()))];
    }
    prepared.battleSeed = request.battleSeed
        ? *request.battleSeed
        : static_cast<std::uint32_t>(random.nextBounded(
            ChessRngStream::BattleSeed,
            static_cast<std::uint64_t>(UINT_MAX) + 1));
    const auto talentSeed = chessBeveSha256("KYS_TALENT_STANDALONE", request.rootSeed, prepared.battleSeed, request.stableBattleId);
    for (int i = 0; i < 4; ++i) prepared.talentBattleSeed |= static_cast<std::uint32_t>(talentSeed[i]) << (8 * i);
    BattleSetupFactory::populateBaseFormation(prepared, *content);

    ChessStandaloneBattleBuild result;
    result.content = std::move(content);
    result.preparedBattle = std::move(prepared);
    result.options = request.options;
    result.rootSeed = request.rootSeed;
    return result;
}

}
