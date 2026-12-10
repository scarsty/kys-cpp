#ifndef KYS_SRC_CHESS_PREPARATION_MODEL_H
#define KYS_SRC_CHESS_PREPARATION_MODEL_H

#include "ChessBattleTerms.h"
#include "ChessCombo.h"
#include "ChessManagementRules.h"
#include "UiGestures.h"
#include "UiTypes.h"

#include <algorithm>
#include <cassert>
#include <optional>
#include <string>

namespace KysChess
{

inline std::string chessLateBloomerSelectionDescription(const ChessGameContent& content, const ChessSessionPiece& piece)
{
    const auto& talent = content.balance().talent(ChessTalentId::LateBloomer);
    const auto* role = content.role(piece.roleId);
    assert(role);
    std::string text = std::format(
        "選定這枚{}作為本局唯一培養對象，選定後不可更換\n"
        "目前{}星、{}勝；達到三星與{}勝後自動突破四星，沿用一般升星加成\n"
        "勝場包含已有勝場、出戰的主線勝利及遠征首次通關；合成取最高勝場並保留培養資格\n"
        "第二枚同名棋子不會獲得資格；出售不退還選擇機會",
        role->Name, piece.star, piece.fightsWon, talent.evolutionWins);
    const int shield = talent.evolutionStatusShields.at(role->Cost - 1);
    if (shield > 0)
    {
        text += std::format("\n突破後每次開戰獲得 {} 狀態護盾，可抵銷負面狀態的持續時間",
            BattleTerms::formatBattleSeconds(shield));
    }
    return text;
}

struct ChessPreparationCombo
{
    const ComboDef* definition{ };
    ChessComboProgress progress;
};

inline std::string chessCompactComboCount(const ChessComboProgress& progress)
{
    return progress.isAntiCombo ? std::format("獨/{}", progress.displayTargetCount)
                               : std::format("{}/{}", progress.effectiveCount, progress.displayTargetCount);
}

// Summary and full list share sorting so high-count inactive combos never displace active ones.
inline std::vector<ChessPreparationCombo> chessPreparationCombos(
    const ChessSessionState& state, const ChessGameContent& content)
{
    auto progresses = evaluateChessComboProgresses(state, content);
    std::vector<ChessPreparationCombo> result;
    for (std::size_t i = 0; i < progresses.size(); ++i)
    {
        if (!content.combos()[i].isNpcOnly)
        {
            result.push_back({ &content.combos()[i], std::move(progresses[i]) });
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& left, const auto& right)
        {
            if (left.progress.active != right.progress.active)
            {
                return left.progress.active;
            }
            return left.progress.effectiveCount > right.progress.effectiveCount;
        });
    return result;
}

// Management stores only stable IDs; selling, merging, or refreshing never transfers an old selection to a new unit in the same slot.
struct ChessPreparationSelection
{
    int instanceId = -1;
    int shopSlot = -1;
    int shopRoleId = -1;

    void selectPiece(int id) { *this = { id, -1, -1 }; }

    void selectShop(int slot, int roleId) { *this = { -1, slot, roleId }; }

    void reconcile(const ChessSessionState& state)
    {
        if (instanceId >= 0 && !state.roster.contains(instanceId))
        {
            *this = { };
        }
        if (shopSlot >= 0 && (shopSlot >= static_cast<int>(state.shop.size()) || state.shop[shopSlot].roleId != shopRoleId))
        {
            *this = { };
        }
    }
};

// First tap arms the action, second tap commits it; shared by touch purchases and sells.
// No timeout so players can finish reading; cleared on action switch, cancel, or opening a modal.
struct ChessPreparationConfirmation
{
    std::string armedKey;

    bool confirm(const std::string& key)
    {
        if (armedKey == key)
        {
            armedKey.clear();
            return true;
        }
        armedKey = key;
        return false;
    }

    void reset() { armedKey.clear(); }

    void cancelUnless(const std::string& key)
    {
        if (armedKey != key)
        {
            reset();
        }
    }
};

enum class ChessPreparationView
{
    Piece,
    Equipment,
    Information,
    Neigongs,
    Neigong
};

// Individual moves append to the destination. Replacements and explicit ordering follow the battle formation.
// Battlefield placement remains managed by formationSlots and is unaffected by management animations.
struct ChessPreparationRosterOrder
{
    std::vector<int> deployed;
    std::vector<int> bench;

    void applyFormationOrder(const ChessAction& action)
    {
        if (action.type == ChessActionType::SetFormation
            || (action.type == ChessActionType::SetDeployment && action.chessInstanceIds.size() == deployed.size()))
            deployed.clear();
    }

    std::optional<ChessAction> reorder(const ChessSessionState& state, int instanceId, int targetSlot) const
    {
        const auto from = std::ranges::find(deployed, instanceId);
        assert(from != deployed.end());
        const auto sourceIndex = from - deployed.begin();
        const auto targetIndex = std::min(targetSlot, static_cast<int>(deployed.size()) - 1);
        if (sourceIndex == targetIndex) return std::nullopt;

        auto order = deployed;
        if (sourceIndex < targetIndex)
            std::rotate(order.begin() + sourceIndex, order.begin() + sourceIndex + 1, order.begin() + targetIndex + 1);
        else
            std::rotate(order.begin() + targetIndex, order.begin() + sourceIndex, order.begin() + sourceIndex + 1);

        auto formation = state.formationSlots;
        auto next = order.begin();
        for (auto& id : formation)
        {
            if (id >= 0) id = *next++;
        }
        return ChessAction{ .type = ChessActionType::SetFormation, .chessInstanceIds = std::move(formation) };
    }

    void reconcile(const ChessSessionState& state)
    {
        const auto keep = [&](std::vector<int>& ids, bool isDeployed)
        {
            std::erase_if(ids, [&](int id)
                {
                    const auto found = state.roster.find(id);
                    return found == state.roster.end() || found->second.deployed != isDeployed;
                });
        };
        keep(deployed, true);
        keep(bench, false);
        for (int id : state.formationSlots)
        {
            if (id >= 0 && !std::ranges::contains(deployed, id))
            {
                deployed.push_back(id);
            }
        }
        for (const auto& [id, piece] : state.roster)
        {
            if (!piece.deployed && !std::ranges::contains(bench, id))
            {
                bench.push_back(id);
            }
        }
    }
};

struct ChessPreparationCardMotion
{
    UiRect from{ };
    UiRect to{ };
    double startedAt{ };
    static constexpr double duration = 220;

    bool active(double now) const { return now < startedAt + duration; }

    UiRect frame(double now) const
    {
        const double t = std::clamp((now - startedAt) / duration, 0.0, 1.0);
        const double eased = 1 - (1 - t) * (1 - t) * (1 - t);
        const auto interpolate = [eased](int start, int end)
        {
            return static_cast<int>(start + (end - start) * eased + 0.5);
        };
        return { interpolate(from.x, to.x), interpolate(from.y, to.y),
            interpolate(from.w, to.w), interpolate(from.h, to.h) };
    }
};

// Hover only previews; once pinned, cursor movement does not switch items and scrolling preserves the equipment selection.
struct ChessPreparationNavigationContext
{
    ChessPreparationView view{ };
    int listPage{ };
    int textPage{ };
    std::string focusKey;
    ChessPreparationSelection selection;
    int equipmentId = -1;
    int equipmentType{ };
    int neigongId = -1;
    std::string information;
};

class ChessPreparationHistory
{
public:
    void push(ChessPreparationNavigationContext context) { entries_.push_back(std::move(context)); }

    void clear() { entries_.clear(); }

    std::optional<ChessPreparationNavigationContext> pop()
    {
        if (entries_.empty())
        {
            return std::nullopt;
        }
        auto context = std::move(entries_.back());
        entries_.pop_back();
        return context;
    }

private:
    std::vector<ChessPreparationNavigationContext> entries_;
};

inline std::optional<int> chessPreparationPurchaseDestination(
    const ChessSessionState& state, const ChessActionResult& result)
{
    for (auto event = result.events.rbegin(); event != result.events.rend(); ++event)
    {
        if ((event->type == ChessSemanticEventType::ChessPurchased
                || event->type == ChessSemanticEventType::ChessMerged)
            && state.roster.contains(event->primaryId))
        {
            return event->primaryId;
        }
    }
    return std::nullopt;
}

inline ChessAction chessPreparationDeployment(const ChessSessionState& state, int instanceId)
{
    ChessAction action;
    action.type = ChessActionType::SetDeployment;
    for (const auto& [id, piece] : state.roster)
    {
        if (piece.deployed && id != instanceId)
        {
            action.chessInstanceIds.push_back(id);
        }
    }
    if (!state.roster.at(instanceId).deployed)
    {
        action.chessInstanceIds.push_back(instanceId);
    }
    return action;
}

inline ChessAction chessPreparationReplacement(const ChessSessionState& state, int incomingId, int outgoingId)
{
    ChessAction action;
    action.type = ChessActionType::SetDeployment;
    for (const auto& [id, piece] : state.roster)
    {
        if (piece.deployed && id != outgoingId)
        {
            action.chessInstanceIds.push_back(id);
        }
    }
    action.chessInstanceIds.push_back(incomingId);
    return action;
}

}    // namespace KysChess

#endif // KYS_SRC_CHESS_PREPARATION_MODEL_H
