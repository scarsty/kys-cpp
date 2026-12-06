#include "BattleRescueRepositionSystem.h"

#include "BattleHealSystem.h"
#include "BattleLogSegments.h"
#include "../Find.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace KysChess::Battle
{

namespace
{

constexpr int ProtectSearchRadius = 10;
constexpr int SupportRadius = 4;
constexpr int ProtectionHealPctMaxHp = 10;
constexpr int ProtectionInvincibilityFrames = 10;
constexpr BattlePresentationColor RescueTextColor{ 160, 220, 255, 255 };
constexpr int RescueTextSize = 24;

int distanceCells(Point lhs, Point rhs)
{
    return std::abs(lhs.x - rhs.x) + std::abs(lhs.y - rhs.y);
}

}  // namespace

BattleRescueRepositionSystem::BattleRescueRepositionSystem(std::vector<BattleRescueCellSnapshot> cells)
    : cells_(std::move(cells))
{
}

int BattleRescueRepositionSystem::cellIndex(Point cell) const
{
    const int x = cell.x - minX_;
    const int y = cell.y - minY_;
    if (x < 0 || y < 0 || x >= width_ || y >= height_)
    {
        return -1;
    }
    return (y + 1) * (width_ + 2) + x + 1;
}

void BattleRescueRepositionSystem::prepareTerrain()
{
    if (!terrain_.empty() || cells_.empty())
    {
        return;
    }

    minX_ = cells_.front().x;
    minY_ = cells_.front().y;
    int maxX = minX_;
    int maxY = minY_;
    for (const auto& cell : cells_)
    {
        minX_ = std::min(minX_, cell.x);
        minY_ = std::min(minY_, cell.y);
        maxX = std::max(maxX, cell.x);
        maxY = std::max(maxY, cell.y);
    }
    width_ = maxX - minX_ + 1;
    height_ = maxY - minY_ + 1;
    const int stride = width_ + 2;
    terrain_.resize(stride * (height_ + 2));
    for (int i = 0; i < static_cast<int>(cells_.size()); ++i)
    {
        const auto& cell = cells_[i];
        auto& entry = terrain_[cellIndex({cell.x, cell.y})];
        assert(entry.snapshotIndex < 0);
        entry.snapshotIndex = i;
        entry.component = cell.walkable ? -1 : 0;
    }

    // Terrain is fixed; label 4-connected regions lazily on the first reposition. Keep a one-cell unwalkable border around the perimeter.
    const int neighborOffsets[] = {1, -1, stride, -stride};
    std::vector<int> frontier;
    frontier.reserve(cells_.size());
    for (int index = 0; index < static_cast<int>(terrain_.size()); ++index)
    {
        if (terrain_[index].component != -1)
        {
            continue;
        }
        const int component = ++componentCount_;
        terrain_[index].component = component;
        frontier.clear();
        frontier.push_back(index);
        for (std::size_t i = 0; i < frontier.size(); ++i)
        {
            for (const int offset : neighborOffsets)
            {
                const int next = frontier[i] + offset;
                if (terrain_[next].component == -1)
                {
                    terrain_[next].component = component;
                    frontier.push_back(next);
                }
            }
        }
    }
}

struct BattleRescueRepositionSystem::SearchSpace
{
    SearchSpace(const BattleRescueRepositionSystem& map, const BattleRescueRepositionInput& input,
        const BattleRescueUnitSnapshot& pulled)
        : map(map), pulled(pulled), occupants(map.terrain_.size(), -1), activeComponents(map.componentCount_ + 1)
    {
        for (const auto& unit : input.units)
        {
            if (!unit.alive)
            {
                continue;
            }
            const int index = map.cellIndex(unit.cell);
            if (index < 0)
            {
                continue;
            }

            occupants[index] = unit.id;
            const int component = map.terrain_[index].component;
            if (component > 0 && unit.id != pulled.id && !unit.isSummonedClone)
            {
                activeComponents[component] = true;
            }
        }
    }

    const BattleRescueCellSnapshot* legalDestination(Point cell) const
    {
        if (cell.x == pulled.cell.x && cell.y == pulled.cell.y)
        {
            return nullptr;
        }
        const int index = map.cellIndex(cell);
        if (index < 0)
        {
            return nullptr;
        }
        const auto& terrain = map.terrain_[index];
        if (!activeComponents[terrain.component])
        {
            return nullptr;
        }
        const auto& snapshot = map.cells_[terrain.snapshotIndex];
        const int liveOccupant = occupants[index];
        if (liveOccupant >= 0)
        {
            return liveOccupant == pulled.id ? &snapshot : nullptr;
        }
        return !snapshot.occupied || snapshot.occupantUnitId == pulled.id ? &snapshot : nullptr;
    }

    const BattleRescueCellSnapshot* executeDestination(const BattleRescueUnitSnapshot& puller) const
    {
        const BattleRescueCellSnapshot* best = nullptr;
        int bestDistance = std::numeric_limits<int>::max();
        // Check in (x, y) order to match existing tie-breaking priority for equidistant cells.
        for (int dx = -1; dx <= 1; ++dx)
        {
            for (int dy = -1; dy <= 1; ++dy)
            {
                if (dx == 0 && dy == 0)
                {
                    continue;
                }
                const Point cell{puller.cell.x + dx, puller.cell.y + dy};
                const int distance = distanceCells(cell, pulled.cell);
                if (distance < bestDistance)
                {
                    if (const auto* destination = legalDestination(cell))
                    {
                        best = destination;
                        bestDistance = distance;
                    }
                }
            }
        }
        return best;
    }

    const BattleRescueRepositionSystem& map;
    const BattleRescueUnitSnapshot& pulled;
    std::vector<int> occupants;
    std::vector<char> activeComponents;
};

namespace
{

std::vector<const BattleRescueUnitSnapshot*> pullCandidates(const BattleRescueRepositionInput& input)
{
    std::vector<const BattleRescueUnitSnapshot*> candidates;
    for (const auto& unit : input.units)
    {
        if (!unit.alive || unit.team != input.pullerTeam || unit.isSummonedClone)
        {
            continue;
        }
        const int remaining = input.mode == BattleRescuePullMode::Execute
            ? unit.forcePullExecuteRemaining : unit.forcePullProtectRemaining;
        if (remaining > 0)
        {
            candidates.push_back(&unit);
        }
    }
    return candidates;
}

struct ProtectionContext
{
    int pullerTeam{};
    std::vector<const BattleRescueUnitSnapshot*> units;
    Point allyCenter{};
    Point enemyCenter{};
    Point backrow{};
};

ProtectionContext makeProtectionContext(
    const BattleRescueRepositionInput& input,
    const BattleRescueUnitSnapshot& pulled)
{
    ProtectionContext context;
    context.pullerTeam = input.pullerTeam;

    Point allySum;
    Point enemySum;
    int allyCount = 0;
    int enemyCount = 0;
    context.units.reserve(input.units.size());
    for (const auto& unit : input.units)
    {
        if (!unit.alive || unit.id == pulled.id)
        {
            continue;
        }
        context.units.push_back(&unit);
        if (unit.team == input.pullerTeam)
        {
            allySum.x += unit.cell.x;
            allySum.y += unit.cell.y;
            ++allyCount;
        }
        else
        {
            enemySum.x += unit.cell.x;
            enemySum.y += unit.cell.y;
            ++enemyCount;
        }
    }
    if (allyCount > 0)
    {
        context.allyCenter.x = allySum.x / allyCount;
        context.allyCenter.y = allySum.y / allyCount;
    }
    if (enemyCount > 0)
    {
        context.enemyCenter.x = enemySum.x / enemyCount;
        context.enemyCenter.y = enemySum.y / enemyCount;
    }
    context.backrow = { context.allyCenter.x - context.enemyCenter.x, context.allyCenter.y - context.enemyCenter.y };
    return context;
}

struct ProtectionChoice
{
    bool valid = false;
    const BattleRescueUnitSnapshot* puller = nullptr;
    Point cell;
    int enemyThreat = std::numeric_limits<int>::max();
    int enemyMinDistance = std::numeric_limits<int>::min();
    int allySupport = std::numeric_limits<int>::min();
    long long backrowProjection = std::numeric_limits<long long>::lowest();
    int pullerDistance = std::numeric_limits<int>::max();
};

bool betterProtectionChoice(const ProtectionChoice& lhs, const ProtectionChoice& rhs)
{
    if (!rhs.valid)
    {
        return lhs.valid;
    }
    if (!lhs.valid)
    {
        return false;
    }
    if (lhs.enemyThreat != rhs.enemyThreat)
    {
        return lhs.enemyThreat < rhs.enemyThreat;
    }
    if (lhs.enemyMinDistance != rhs.enemyMinDistance)
    {
        return lhs.enemyMinDistance > rhs.enemyMinDistance;
    }
    if (lhs.allySupport != rhs.allySupport)
    {
        return lhs.allySupport > rhs.allySupport;
    }
    if (lhs.backrowProjection != rhs.backrowProjection)
    {
        return lhs.backrowProjection > rhs.backrowProjection;
    }
    if (lhs.pullerDistance != rhs.pullerDistance)
    {
        return lhs.pullerDistance < rhs.pullerDistance;
    }
    if (lhs.cell.x != rhs.cell.x)
    {
        return lhs.cell.x < rhs.cell.x;
    }
    return lhs.cell.y < rhs.cell.y;
}

ProtectionChoice protectionChoiceForCell(
    const ProtectionContext& context,
    const BattleRescueUnitSnapshot& puller,
    Point cell)
{
    ProtectionChoice choice;
    choice.valid = true;
    choice.puller = &puller;
    choice.cell = cell;
    choice.enemyThreat = 0;
    choice.enemyMinDistance = std::numeric_limits<int>::max();
    choice.allySupport = 0;
    choice.pullerDistance = distanceCells(cell, puller.cell);

    for (const auto* unit : context.units)
    {
        const int distance = distanceCells(cell, unit->cell);
        if (unit->team == context.pullerTeam)
        {
            if (distance <= SupportRadius)
            {
                ++choice.allySupport;
            }
        }
        else
        {
            choice.enemyMinDistance = std::min(choice.enemyMinDistance, distance);
            if (distance <= SupportRadius)
            {
                ++choice.enemyThreat;
            }
        }
    }
    if (choice.enemyMinDistance == std::numeric_limits<int>::max())
    {
        choice.enemyMinDistance = 1000000;
    }
    if (context.backrow.x != 0 || context.backrow.y != 0)
    {
        const Point candidateFromAlly{ cell.x - context.allyCenter.x, cell.y - context.allyCenter.y };
        choice.backrowProjection = static_cast<long long>(candidateFromAlly.x) * context.backrow.x
            + static_cast<long long>(candidateFromAlly.y) * context.backrow.y;
    }
    return choice;
}

BattleVisualEvent floatingTextEvent(int targetUnitId)
{
    BattleVisualEvent event;
    event.type = BattleVisualEventType::FloatingText;
    event.targetUnitId = targetUnitId;
    event.text = "挪移";
    event.color = RescueTextColor;
    event.textSize = RescueTextSize;
    return event;
}

BattleLogEvent statusEvent(int sourceUnitId, int targetUnitId, std::string text)
{
    BattleLogEvent event;
    event.type = BattleLogEventType::Status;
    event.sourceUnitId = sourceUnitId;
    event.targetUnitId = targetUnitId;
    event.segments = battleLogText(std::move(text), BattleLogTextTone::SkillName);
    return event;
}

BattleLogEvent healEvent(int sourceUnitId, int targetUnitId, int amount)
{
    BattleLogEvent event;
    event.type = BattleLogEventType::Heal;
    event.sourceUnitId = sourceUnitId;
    event.targetUnitId = targetUnitId;
    event.amount = amount;
    event.resourceId = BattleResourceSemanticId::HitPoints;
    event.segments = battleLogText("保護挪移", BattleLogTextTone::SkillName);
    return event;
}

void commitProtectionResult(
    BattleRescueRepositionResult& result,
    const BattleRescueUnitSnapshot& pulled,
    const BattleRescueUnitSnapshot& puller,
    const BattleRescueCellSnapshot& destination)
{
    result.teleport = BattleRescueTeleportDelta{ pulled.id, puller.id, { destination.x, destination.y }, destination.position };
    result.counterDelta = { puller.id, -1, 0 };
    BattleHealRequest request;
    request.sourceUnitId = puller.id;
    request.targetUnitId = pulled.id;
    request.source = {
        .kind = EffectSourceKind::Combo,
        .sourceId = -1,
        .ownerUnitId = puller.id,
        .sourceTeam = puller.team,
    };
    request.kind = BattleHealKind::Rescue;
    request.amount = targetMaxHpHealAmount(0, ProtectionHealPctMaxHp, 1);
    const auto heal = resolveHeal(
        request,
        { puller.id, puller.alive, puller.hp, puller.maxHp },
        { pulled.id, pulled.alive, pulled.hp, pulled.maxHp },
        pulled.healModifiers);
    result.heal = { pulled.id, heal.appliedAmount, request };
    result.invincibility = { pulled.id, ProtectionInvincibilityFrames };
    if (result.heal.amount > 0)
    {
        result.logEvents.push_back(healEvent(puller.id, pulled.id, result.heal.amount));
    }
    result.logEvents.push_back(statusEvent(puller.id, pulled.id, "保護挪移"));
    result.logEvents.push_back(statusEvent(puller.id, pulled.id,
        std::format("短暫無敵（{}）", BattleTerms::formatBattleSeconds(ProtectionInvincibilityFrames))));
    result.visualEvents.push_back(floatingTextEvent(pulled.id));
}

void commitExecuteResult(
    BattleRescueRepositionResult& result,
    const BattleRescueUnitSnapshot& pulled,
    const BattleRescueUnitSnapshot& puller,
    const BattleRescueCellSnapshot& destination)
{
    result.teleport = BattleRescueTeleportDelta{ pulled.id, puller.id, { destination.x, destination.y }, destination.position };
    result.counterDelta = { puller.id, 0, -1 };
    result.basicCounterAttack = BattleRescueBasicCounterAttackCommand{ puller.id, pulled.id };
    result.logEvents.push_back(statusEvent(puller.id, pulled.id, "處決挪移"));
    result.visualEvents.push_back(floatingTextEvent(pulled.id));
}

}  // namespace

BattleRescueRepositionResult BattleRescueRepositionSystem::resolveAdjacent(
    const BattleRescueRepositionInput& input, int pullerUnitId)
{
    const auto& pulled = requireById(input.units, input.pulledUnitId);
    const auto& puller = requireById(input.units, pullerUnitId);
    assert(pulled.alive && puller.alive);
    prepareTerrain();
    const SearchSpace searchSpace(*this, input, pulled);
    const auto* destination = searchSpace.executeDestination(puller);
    if (!destination) return {};
    BattleRescueRepositionResult result;
    result.teleport = BattleRescueTeleportDelta{
        pulled.id, puller.id, { destination->x, destination->y }, destination->position };
    result.logEvents.push_back(statusEvent(puller.id, pulled.id, "開場挪移"));
    result.visualEvents.push_back(floatingTextEvent(pulled.id));
    return result;
}

BattleRescueRepositionResult BattleRescueRepositionSystem::resolve(
    const BattleRescueRepositionInput& input)
{
    const auto& pulled = requireById(input.units, input.pulledUnitId);
    if (!pulled.alive)
    {
        return {};
    }

    auto candidates = pullCandidates(input);
    if (candidates.empty())
    {
        return {};
    }

    prepareTerrain();
    const SearchSpace searchSpace(*this, input, pulled);
    std::sort(candidates.begin(), candidates.end(), [&](const auto* lhs, const auto* rhs)
        {
            const int lhsDistance = distanceCells(lhs->cell, pulled.cell);
            const int rhsDistance = distanceCells(rhs->cell, pulled.cell);
            if (lhsDistance != rhsDistance)
            {
                return lhsDistance < rhsDistance;
            }
            return lhs->id < rhs->id;
        });

    BattleRescueRepositionResult result;
    if (input.mode == BattleRescuePullMode::Execute)
    {
        for (const auto* puller : candidates)
        {
            if (const auto* destination = searchSpace.executeDestination(*puller))
            {
                commitExecuteResult(result, pulled, *puller, *destination);
                break;
            }
        }
        return result;
    }

    const auto context = makeProtectionContext(input, pulled);
    ProtectionChoice best;
    const BattleRescueCellSnapshot* destination = nullptr;
    for (const auto* puller : candidates)
    {
        for (int dx = -ProtectSearchRadius; dx <= ProtectSearchRadius; ++dx)
        {
            const int remainingDistance = ProtectSearchRadius - std::abs(dx);
            for (int dy = -remainingDistance; dy <= remainingDistance; ++dy)
            {
                const Point cell{puller->cell.x + dx, puller->cell.y + dy};
                if (const auto* legal = searchSpace.legalDestination(cell))
                {
                    const auto choice = protectionChoiceForCell(context, *puller, cell);
                    if (betterProtectionChoice(choice, best))
                    {
                        best = choice;
                        destination = legal;
                    }
                }
            }
        }
    }
    if (destination)
    {
        commitProtectionResult(result, pulled, *best.puller, *destination);
    }
    return result;
}

}  // namespace KysChess::Battle
