#include "ChessProgressionPlan.h"

#include "ChessRewardRules.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <format>

namespace KysChess
{
namespace
{

constexpr std::array<const char*, 10> kChineseActNumerals{
    "一", "二", "三", "四", "五", "六", "七", "八", "九", "十",
};

std::string actTitle(int actIndex, std::string_view themeTitle)
{
    if (actIndex >= 0 && actIndex < static_cast<int>(kChineseActNumerals.size()))
    {
        return std::format("第{}卷 · {}", kChineseActNumerals[actIndex], themeTitle);
    }
    return std::format("第{}卷 · {}", actIndex + 1, themeTitle);
}

std::string tierRangeText(int minTier, int maxTier)
{
    if (minTier == maxTier)
    {
        return std::format("{}階", minTier);
    }
    return std::format("{}-{}階", minTier, maxTier);
}

std::vector<int> neigongTiersForMilestone(const ChessGameContent& content, int bossIndex)
{
    for (auto found = content.neigongConfig().tiersByBoss.rbegin();
         found != content.neigongConfig().tiersByBoss.rend();
         ++found)
    {
        if (found->first <= bossIndex)
        {
            return found->second;
        }
    }
    return { 1 };
}

}    // namespace

const ChessStageThemeInfo& chessStageThemeInfo(ChessStageThemeId theme)
{
    static constexpr std::array<ChessStageThemeInfo, 8> kThemes{{
        {
            .id = ChessStageThemeId::LeiguSpring,
            .title = "擂鼓初試",
            .venueName = "擂鼓竹廬",
            .summary = "春日竹影清風，初登珍瓏演武台。",
            .hubSubMapId = 53,
            .battleBiomeTheme = BiomeThemeOverride::SpringBamboo,
            .accentR = 148,
            .accentG = 201,
            .accentB = 148,
        },
        {
            .id = ChessStageThemeId::JiangnanRiverside,
            .title = "江南水會",
            .venueName = "蘆灣渡口",
            .summary = "煙雨蘆洲水岸，群俠雲集會盟。",
            .hubSubMapId = 1001,
            .battleBiomeTheme = BiomeThemeOverride::JiangnanRiverside,
            .accentR = 128,
            .accentG = 196,
            .accentB = 208,
        },
        {
            .id = ChessStageThemeId::SongshanAutumn,
            .title = "嵩山演武",
            .venueName = "古剎石庭",
            .summary = "秋楓銀杏古剎，門派高手切磋交鋒。",
            .hubSubMapId = 1002,
            .battleBiomeTheme = BiomeThemeOverride::SongshanAutumn,
            .accentR = 224,
            .accentG = 176,
            .accentB = 96,
        },
        {
            .id = ChessStageThemeId::SnowPeak,
            .title = "雪嶺邊關",
            .venueName = "孤峰雪驛",
            .summary = "寒雪松濤古驛，北境群雄苦戰。",
            .hubSubMapId = 1003,
            .battleBiomeTheme = BiomeThemeOverride::SnowPeak,
            .accentR = 174,
            .accentG = 208,
            .accentB = 232,
        },
        {
            .id = ChessStageThemeId::PalaceFinale,
            .title = "丹陛問鼎",
            .venueName = "紫禁金台",
            .summary = "暮色丹陛金台，神兵匯聚決戰巔峰。",
            .hubSubMapId = 1004,
            .battleBiomeTheme = BiomeThemeOverride::PalaceFinale,
            .accentR = 228,
            .accentG = 148,
            .accentB = 116,
        },
        {
            .id = ChessStageThemeId::SanctumGauntlet,
            .title = "秘窟決戰",
            .venueName = "幽谷聖堂",
            .summary = "玄岩火炬秘窟，困難模式終極宗師試煉。",
            .hubSubMapId = 1005,
            .battleBiomeTheme = BiomeThemeOverride::SanctumGauntlet,
            .accentR = 210,
            .accentG = 152,
            .accentB = 222,
        },
        {
            .id = ChessStageThemeId::PeachValley,
            .title = "桃源尋蹤",
            .venueName = "落英別院",
            .summary = "斜陽穿過月洞門，落英深處再會群俠。",
            .hubSubMapId = 1006,
            .battleBiomeTheme = BiomeThemeOverride::PeachValley,
            .accentR = 245,
            .accentG = 169,
            .accentB = 159,
        },
        {
            .id = ChessStageThemeId::StarTerrace,
            .title = "星臺問道",
            .venueName = "七星臺",
            .summary = "松間明月照渾儀，群俠踏斗布陣。",
            .hubSubMapId = 1007,
            .battleBiomeTheme = BiomeThemeOverride::StarTerrace,
            .accentR = 117,
            .accentG = 207,
            .accentB = 230,
        },
    }};
    const auto index = static_cast<std::size_t>(theme);
    assert(index < kThemes.size());
    return kThemes[index];
}

ChessStageThemeId chessStageThemeForAct(int actIndex, int totalActs)
{
    if (actIndex <= 0)
    {
        return ChessStageThemeId::LeiguSpring;
    }
    if (totalActs >= 8 && actIndex >= totalActs - 1)
    {
        return ChessStageThemeId::SanctumGauntlet;
    }
    if (actIndex >= totalActs - 1 || (totalActs >= 8 && actIndex == totalActs - 2))
    {
        return ChessStageThemeId::PalaceFinale;
    }
    switch (actIndex)
    {
    case 1: return ChessStageThemeId::JiangnanRiverside;
    case 2: return ChessStageThemeId::PeachValley;
    case 3: return ChessStageThemeId::SongshanAutumn;
    case 4: return ChessStageThemeId::StarTerrace;
    default: return ChessStageThemeId::SnowPeak;
    }
}

ChessStageThemeId chessStageThemeForFight(int fightIndex, const BalanceConfig& balance)
{
    const int totalFights = std::max(1, balance.totalFights);
    const int actLength = balance.bossInterval > 0 ? balance.bossInterval : 4;
    const int totalActs = (totalFights + actLength - 1) / actLength;
    const int clampedFight = std::clamp(fightIndex, 0, totalFights - 1);
    return chessStageThemeForAct(clampedFight / actLength, totalActs);
}

ChessBattleVisualTheme chessBattleThemeForSession(
    const ChessSessionState& state,
    const ChessGameContent& content)
{
    if (!state.preparedBattle || state.preparedBattle->kind != PreparedChessBattleKind::Campaign)
    {
        return {};
    }
    const auto& balance = content.balance();
    const int fightNumber = state.fight + 1;
    const auto stageTheme = chessStageThemeForFight(state.fight, balance);
    const bool milestone = balance.bossInterval > 0 && fightNumber % balance.bossInterval == 0;
    return {
        .biomeTheme = chessStageThemeInfo(stageTheme).battleBiomeTheme,
        .milestone = milestone,
    };
}

const ChessProgressionNode* ChessProgressionRoadmap::node(int id) const
{
    if (id < 0 || id >= static_cast<int>(nodes.size()))
    {
        return nullptr;
    }
    return &nodes[static_cast<std::size_t>(id)];
}

const ChessProgressionNode* ChessProgressionRoadmap::currentNode() const
{
    if (nodes.empty())
    {
        return nullptr;
    }
    return node(std::clamp(currentNodeId, 0, static_cast<int>(nodes.size()) - 1));
}

const ChessProgressionAct* ChessProgressionRoadmap::currentAct() const
{
    const auto* active = currentNode();
    if (!active || active->actIndex < 0 || active->actIndex >= static_cast<int>(acts.size()))
    {
        return nullptr;
    }
    return &acts[static_cast<std::size_t>(active->actIndex)];
}

ChessProgressionRoadmap buildChessProgressionRoadmap(
    const ChessSessionState& state,
    const ChessGameContent& content)
{
    const auto& balance = content.balance();
    const int totalFights = std::max(1, balance.totalFights);
    const int actLength = balance.bossInterval > 0 ? balance.bossInterval : 4;
    const int totalActs = (totalFights + actLength - 1) / actLength;
    const int growthDivisor = std::max(1, totalFights - 1);

    ChessProgressionRoadmap roadmap;
    roadmap.campaignComplete = state.campaignComplete || state.fight >= totalFights;
    roadmap.currentNodeId = std::clamp(state.fight, 0, totalFights - 1);
    roadmap.acts.reserve(static_cast<std::size_t>(totalActs));
    roadmap.nodes.reserve(static_cast<std::size_t>(totalFights));

    for (int actIndex = 0; actIndex < totalActs; ++actIndex)
    {
        const auto theme = chessStageThemeForAct(actIndex, totalActs);
        const auto& info = chessStageThemeInfo(theme);
        roadmap.acts.push_back({
            .actIndex = actIndex,
            .title = actTitle(actIndex, info.title),
            .venueName = std::string(info.venueName),
            .theme = theme,
        });
    }

    for (int fightIndex = 0; fightIndex < totalFights; ++fightIndex)
    {
        const int fightNumber = fightIndex + 1;
        const int actIndex = fightIndex / actLength;
        const int stageInAct = fightIndex % actLength;
        const auto theme = roadmap.acts[static_cast<std::size_t>(actIndex)].theme;
        const bool milestone = balance.bossInterval > 0 && fightNumber % balance.bossInterval == 0;

        ChessProgressionNode node;
        node.id = fightIndex;
        node.fightNumber = fightNumber;
        node.actIndex = actIndex;
        node.stageInAct = stageInAct;
        node.lane = 0;
        if (fightIndex + 1 < totalFights)
        {
            node.nextNodeIds.push_back(fightIndex + 1);
        }
        node.isMilestone = milestone;
        node.isFinal = fightNumber == totalFights;
        node.noEnemySynergy = std::ranges::contains(balance.noSynergyFights, fightNumber);
        node.theme = theme;
        node.baseGold = balance.rewardBase
            + fightIndex * balance.rewardGrowth / growthDivisor
            + (milestone ? balance.bossRewardBonus : 0);
        node.experience = milestone ? balance.bossBattleExp : balance.battleExp;

        if (!balance.enemyTable.empty())
        {
            const auto& slots = balance.enemyTable[std::min(fightIndex, static_cast<int>(balance.enemyTable.size()) - 1)];
            node.enemyCount = static_cast<int>(slots.size());
            if (!slots.empty())
            {
                node.enemyMinStar = slots.front().star;
                node.enemyMaxStar = slots.front().star;
                node.enemyMinTier = slots.front().tier;
                node.enemyMaxTier = slots.front().tier;
                for (const auto& slot : slots)
                {
                    node.enemyMinStar = std::min(node.enemyMinStar, slot.star);
                    node.enemyMaxStar = std::max(node.enemyMaxStar, slot.star);
                    node.enemyMinTier = std::min(node.enemyMinTier, slot.tier);
                    node.enemyMaxTier = std::max(node.enemyMaxTier, slot.tier);
                }
            }
        }

        for (const auto& enemyEquip : balance.enemyEquipmentLevels)
        {
            if (fightNumber >= enemyEquip.fight)
            {
                node.enemyEquipmentCount = enemyEquip.count;
                node.enemyEquipmentMaxTier = enemyEquip.maxTier;
                node.enemyDualEquipment = enemyEquip.equipBoth;
            }
        }

        if (milestone)
        {
            const int bossIndex = (fightNumber - 1) / balance.bossInterval;
            const auto tiers = neigongTiersForMilestone(content, bossIndex);
            const auto [minIt, maxIt] = std::ranges::minmax_element(tiers);
            const int minTier = minIt != tiers.end() ? *minIt : 1;
            const int maxTier = maxIt != tiers.end() ? *maxIt : 1;
            node.rewards.push_back({
                .kind = ChessProgressionRewardKind::Neigong,
                .minTier = minTier,
                .maxTier = maxTier,
                .count = content.neigongConfig().choiceCount,
                .extraCost = content.neigongConfig().additionalOptionCost,
                .shortLabel = "內功",
                .detail = std::format("內功選擇（{}，免費 {} 選 1）",
                    tierRangeText(minTier, maxTier), content.neigongConfig().choiceCount),
            });
        }

        const auto appendEquipmentRewards = [&](const auto& rewards, bool isTalentExtra) {
            for (const auto& reward : rewards)
            {
                if (reward.fight != fightNumber)
                {
                    continue;
                }
                const int freeChoices = chessEquipmentRewardFreeChoices(reward, state.talent, isTalentExtra);
                node.rewards.push_back({
                    .kind = isTalentExtra ? ChessProgressionRewardKind::TalentEquipment : ChessProgressionRewardKind::Equipment,
                    .minTier = reward.minTier,
                    .maxTier = reward.maxTier,
                    .count = freeChoices,
                    .extraCost = reward.additionalOptionCost,
                    .shortLabel = isTalentExtra ? "天賦裝" : "裝備",
                    .detail = std::format("{}（{}，免費 {} 選 1，加選 {} 金）",
                        isTalentExtra ? "天賦額外裝備" : "裝備選擇",
                        tierRangeText(reward.minTier, reward.maxTier),
                        freeChoices,
                        reward.additionalOptionCost),
                });
            }
        };
        appendEquipmentRewards(balance.playerEquipmentRewards, false);
        if (const auto extra = balance.talentEquipmentRewards.find(state.talent);
            extra != balance.talentEquipmentRewards.end())
        {
            appendEquipmentRewards(extra->second, true);
        }

        for (const auto& unlock : balance.banUnlocks)
        {
            if (fightNumber < totalFights && unlock.afterFight == fightNumber)
            {
                node.rewards.push_back({
                    .kind = ChessProgressionRewardKind::ForcedBan,
                    .minTier = 1,
                    .maxTier = unlock.maxTier,
                    .count = unlock.slots,
                    .shortLabel = "封禁",
                    .detail = std::format("封禁解鎖 +{} 位（限 {} 費以下）", unlock.slots, unlock.maxTier),
                });
            }
        }

        if (balance.talents.contains(state.talent)
            && balance.talent(state.talent).legendaryShop
            && balance.legendaryShop.unlockFight > 0
            && balance.legendaryShop.unlockFight == fightNumber)
        {
            node.rewards.push_back({
                .kind = ChessProgressionRewardKind::DivineWeaponShop,
                .minTier = 4,
                .maxTier = 4,
                .count = 1,
                .extraCost = balance.legendaryShop.price,
                .shortLabel = "神兵坊",
                .detail = std::format("開啟神兵商店（{} 金選購傳說裝備）", balance.legendaryShop.price),
            });
        }

        roadmap.acts[static_cast<std::size_t>(actIndex)].nodeIds.push_back(node.id);
        roadmap.nodes.push_back(std::move(node));
    }

    return roadmap;
}

}    // namespace KysChess
