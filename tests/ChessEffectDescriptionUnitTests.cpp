#include "ChessEffectDescription.h"
#include "ChessGameplayEffect.h"
#include "ChessUiCommon.h"
#include "battle/BattleEffectSystem.h"

#include <catch2/catch_test_macros.hpp>
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <regex>

using namespace KysChess;

namespace
{
std::vector<GameplayEffect> configured(std::string_view yaml)
{
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t id{};
    REQUIRE(parseGameplayEffects(YAML::Load(std::string(yaml)), effects, rules, id, "描述測試"));
    return effects;
}
}

TEST_CASE("Effect rows omit terminal punctuation and abbreviated summaries follow wording conventions", "[chess][effects][description][catalog]")
{
    const std::regex periodicPrefix("^每[0-9]+幀[^：]");
    for (const auto& entry : gameplayEffectCatalog())
    {
        std::vector<int> values;
        for (const auto& parameter : entry.parameters)
            values.push_back(parameter.choices.empty() ? std::clamp(20, parameter.minimum, parameter.maximum) : 0);

        const auto checkDescription = [&] {
            const auto effect = entry.create(values);
            for (const auto style : {EffectDescriptionStyle::Compact, EffectDescriptionStyle::Full})
            {
                const auto description = effect->describe(style);
                INFO(entry.name << " | " << description);
                CHECK_FALSE(description.empty());
                CHECK_FALSE(description.ends_with("。"));
                CHECK_FALSE(description.ends_with("；"));
                CHECK(joinEffectDescriptionRows(describeGameplayEffects(
                    std::span<const GameplayEffect>(&effect, 1), style)) == description);
            }
            const auto text = joinEffectDescriptionRows(describeGameplayEffects(
                std::span<const GameplayEffect>(&effect, 1), EffectDescriptionStyle::Compact));
            INFO(entry.name << " | " << text);
            CHECK_FALSE(text.empty());
            for (const auto detail : {"至少1", "最低1", "每次最低", "非無敵", "重複施加", "刷新時間", "此來源", "保留當前", "不影響自身", "遇障礙停止"})
                CHECK_FALSE(text.contains(detail));
            if (text == effect->describe(EffectDescriptionStyle::Full)) return;
            for (const auto trigger : {"出招", "命中", "技能命中", "主擊命中", "受擊", "擊殺", "開場", "破盾", "陣亡", "絕招"})
            {
                if (text.starts_with(trigger) && !text.starts_with("出招結束：") && !text.starts_with("絕招就緒："))
                    CHECK(text.starts_with(std::string(trigger) + "："));
            }
            CHECK_FALSE(std::regex_search(text, periodicPrefix));
            CHECK_FALSE(text.contains("。"));
            CHECK_FALSE(text.contains("，持續"));
        };
        checkDescription();
        for (std::size_t index = 0; index < entry.parameters.size(); ++index)
        {
            const auto& parameter = entry.parameters[index];
            for (int choice = 1; choice < static_cast<int>(parameter.choices.size()); ++choice)
            {
                values[index] = choice;
                checkDescription();
            }
            if (!parameter.choices.empty()) values[index] = 0;
        }
    }
}

TEST_CASE("Descriptions belong to reusable effects and follow their parameters", "[chess][effects][description]")
{
    auto first = configured("[{類型: 技能增傷, 百分比: 15}]");
    auto second = configured("[{類型: 技能增傷, 百分比: 25}]");
    CHECK(first.front()->describe(EffectDescriptionStyle::Compact) == "武功傷害+15%");
    CHECK(second.front()->describe(EffectDescriptionStyle::Compact) == "武功傷害+25%");
    CHECK(joinEffectDescriptionRows(describeGameplayEffects(first, EffectDescriptionStyle::Compact))
        == "武功傷害+15%");
    CHECK(first.front()->describe(EffectDescriptionStyle::Full) == "武功傷害+15%");
}

TEST_CASE("Exact frame counts follow converted durations through glossary layout", "[chess][effects][description][glossary]")
{
    const auto effects = configured(R"(
- {類型: 定時無敵, 間隔幀數: 17, 持續幀數: 2}
- {類型: 御劍友軍必中, 持續幀數: 60}
- {類型: 定時無敵, 間隔幀數: 17, 持續幀數: 2}
)");
    auto description = describeGameplayEffects(effects, EffectDescriptionStyle::Full);
    appendStandaloneDescriptionRow(description, "每秒1次");
    const auto rows = panelTextRowsForEffectDescription(description);
    const auto pages = paginatePanelText(layoutPanelText(rows, 160, 18, true), 54);
    REQUIRE(pages.size() > 1);
    std::vector<std::pair<int, std::string>> durations;
    for (const auto& page : pages)
        for (const auto& line : page)
            for (const auto& link : line.terms)
                if (const auto* duration = std::get_if<ChessDurationLink>(&link.topic))
                    durations.emplace_back(duration->frames, line.text.substr(link.start, link.end - link.start));

    const std::vector<std::pair<int, std::string>> expected{
        {17, "0.28秒"}, {2, "0.03秒"}, {60, "1秒"}, {17, "0.28秒"}, {2, "0.03秒"}};
    CHECK(durations == expected);
}

TEST_CASE("Execute and afterimage summaries describe the actual outcomes", "[chess][effects][description][glossary]")
{
    const auto effects = configured(R"(
- {類型: 低血機率處決, 機率百分比: 37, 生命門檻百分比: 45, 處決生命百分比: 100}
- {類型: 出招殘影攻擊, 持續幀數: 90, 敵人數: 4, 殘影數: 3, 殘影傷害百分比: 45}
)");
    const auto rows = effectDescriptionTextRows(describeGameplayEffects(effects, EffectDescriptionStyle::Compact));
    REQUIRE(rows.size() == 2);
    CHECK(rows[0] == "主擊命中：敵人生命≤45%時，37%機率處決");
    CHECK(rows[1] == "出招：1.5秒內，每次出手向最近4敵中的其他目標發出最多3道殘影，每道45%威力");
    CHECK(effects[0]->describe(EffectDescriptionStyle::Full).contains("每招對每名敵人只判定一次"));
    CHECK(effects[1]->describe(EffectDescriptionStyle::Full).contains("向其餘敵人各發1道殘影，最多3道"));
}

TEST_CASE("Equipment and synergy wording preserves the actual trigger in both views", "[chess][effects][description]")
{
    const auto effects = configured(R"(
- {類型: 出招生成分身, 分身數: 2}
- {類型: 機率命中眩暈, 機率百分比: 37, 持續幀數: 19}
- {類型: 命中施毒, 中毒次數: 4, 生命傷害百分比: 3}
)");
    const auto rows = effectDescriptionTextRows(describeGameplayEffects(effects, EffectDescriptionStyle::Full));
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].contains("開場時全隊最多生成2個"));
    CHECK(rows[1] == "主擊命中時有37%機率使目標眩暈0.32秒");
    CHECK(rows[2].contains("當前生命3%的中毒傷害，共4次"));
    CHECK(effectDescriptionTextRows(describeGameplayEffects(effects, EffectDescriptionStyle::Compact)) == rows);
}

TEST_CASE("Reflection descriptions distinguish the damage ratio from the projectile chance", "[chess][effects][description]")
{
    const auto effects = configured(R"(
- {類型: 技能反彈加成, 百分比: 32}
- {類型: 彈道反射, 百分比: 15}
)");
    const std::vector<std::string> expected{
        "武功傷害返還比例+32%",
        "受遠程彈道命中時，發出回擊彈道的機率+15%",
    };
    for (const auto style : { EffectDescriptionStyle::Compact, EffectDescriptionStyle::Full })
        CHECK(effectDescriptionTextRows(describeGameplayEffects(effects, style)) == expected);
}

TEST_CASE("Afflicted hit shield descriptions retain the cap and cast limit in one short sentence",
          "[chess][effects][description][afflicted-shield]")
{
    const auto effect = configured(
        "[{類型: 命中負面敵人護盾, 生命百分比: 5, 護盾上限百分比: 20}]").front();
    CHECK(effect->describe(EffectDescriptionStyle::Full)
        == "每招首次命中有負面狀態的敵人時，獲得最大生命5%的護盾，上限為最大生命的20%");
    CHECK(effect->describe(EffectDescriptionStyle::Compact)
        == effect->describe(EffectDescriptionStyle::Full));
}

TEST_CASE("Combo point attack descriptions explain total points beyond the highest tier",
          "[chess][effects][description][combo-points]")
{
    const auto effect = configured("[{類型: 羈絆值攻擊加成, 每點攻擊: 13}]").front();
    CHECK(effect->describe(EffectDescriptionStyle::Full)
        == "此羈絆每有1點羈絆值，攻擊+13，超出最高門檻仍計入");
    CHECK(effect->describe(EffectDescriptionStyle::Compact) == effect->describe(EffectDescriptionStyle::Full));
}

TEST_CASE("Low health combo attack descriptions specify other members",
          "[chess][effects][description][member-team-attack]")
{
    const auto effect = configured(
        "[{類型: 成員低血全員增攻, 生命門檻百分比: 50, 攻擊百分比: 23, 持續幀數: 9}]").front();
    CHECK(effect->describe(EffectDescriptionStyle::Full)
        == "每名成員每戰首次生命低於50%時，其他羈絆成員攻擊+23%，持續0.15秒");
    CHECK(effect->describe(EffectDescriptionStyle::Compact)
        == effect->describe(EffectDescriptionStyle::Full));
}

TEST_CASE("Xuanming descriptions restrict reapplied poison to poisoned enemies",
          "[chess][effects][description][poison][xuanming]")
{
    const auto effect = configured(
        "[{類型: 全體引毒再施毒, 中毒次數: 3, 生命傷害百分比: 4}]").front();
    CHECK(effect->describe(EffectDescriptionStyle::Full)
        == "出招立即結算所有中毒敵人的剩餘中毒傷害，僅對這些敵人再施加持續1.5秒的中毒；"
           "新中毒每0.5秒造成目標當前生命4%的中毒傷害，最低1點，共3次；取代原有中毒");
    CHECK(effect->describe(EffectDescriptionStyle::Compact)
        == "出招：結算全敵剩餘中毒傷害，僅對中毒者再施毒1.5秒");
}

TEST_CASE("Descriptions distinguish damage channels and explain debuff consequences", "[chess][effects][description]")
{
    auto effects = configured(R"(
- {類型: 固定傷害加成, 點數: 15}
- {類型: 目標周圍純粹傷害, 每星傷害: 100, 方形邊長: 5}
- {類型: 命中禁療減速, 持續幀數: 90}
- {類型: 命中易傷減療, 持續幀數: 120}
)");
    const auto text = joinEffectDescriptionRows(describeGameplayEffects(effects, EffectDescriptionStyle::Full));
    CHECK(text.find("傷害+15點") != std::string::npos);
    CHECK(text.find("每星100純粹傷害") != std::string::npos);
    CHECK(text.find("無法恢復生命且速度降低25%") != std::string::npos);
    CHECK(text.find("承受傷害增加25%、受到治療減少75%") != std::string::npos);
    CHECK(text.find("寒毒") == std::string::npos);
    CHECK(text.find("枯骨") == std::string::npos);
}

TEST_CASE("Compact cards omit terminal punctuation and retain mechanical qualifiers", "[chess][effects][description]")
{
    auto effects = configured(R"(
- {類型: 固定承傷修正, 點數: -15}
- {類型: 命中禁療減速, 持續幀數: 90}
- {類型: 保護低血友軍, 友軍數: 5, 承傷上限百分比: 15}
)");
    const auto rows = effectDescriptionTextRows(describeGameplayEffects(effects, EffectDescriptionStyle::Compact));
    REQUIRE(rows.size() == 3);
    for (const auto& row : rows) CHECK_FALSE(row.ends_with("。"));
    CHECK(rows[0] == "每次承受傷害-15點");
    CHECK(rows[1] == "命中：禁療、速度-25%，1.5秒");
    CHECK(rows[2] == "出招：血比最低5名友軍，下次承傷≤血上限15%");
    const auto full = joinEffectDescriptionRows(describeGameplayEffects(effects, EffectDescriptionStyle::Full));
    CHECK(full.contains(rows[0]));
    CHECK(full.find("無法恢復生命且速度降低25%") != std::string::npos);
    CHECK(full.find("每人抵擋一次傷害") != std::string::npos);
}

TEST_CASE("Combo threshold descriptions append management rules after battle effects", "[chess][effects][description]")
{
    auto effects = configured("[{類型: 技能增傷, 百分比: 15}]");
    const std::vector<ChessNonBattleRule> rules{FreeShopRefreshRule{}, BattleMapChoiceRule{}};

    const auto full = effectDescriptionTextRows(describeGameplayEffectsAndManagementRules(
        effects, rules, EffectDescriptionStyle::Full));
    REQUIRE(full.size() == 3);
    CHECK(full[0] == "武功傷害+15%");
    CHECK(full[1] == "勝利後可免費刷新商店1次，最多保留1次");
    CHECK(full[2] == "戰前可選擇戰場");

    const auto compact = effectDescriptionTextRows(describeGameplayEffectsAndManagementRules(
        effects, rules, EffectDescriptionStyle::Compact));
    CHECK(compact == full);

    const std::vector<ChessNonBattleRule> goldRules{VictoryGoldRule{2}};
    const auto managementOnly = effectDescriptionTextRows(describeGameplayEffectsAndManagementRules(
        {}, goldRules, EffectDescriptionStyle::Compact));
    REQUIRE(managementOnly.size() == 1);
    CHECK(managementOnly[0] == "勝利時若有成員存活，按出戰成員的最高星級，每星獲得2金幣");
}

TEST_CASE("Compound effects describe their complete lifecycle without runtime reconstruction", "[chess][effects][description]")
{
    auto effects = configured("[{類型: 承傷蓄力加傷, 傷害轉換百分比: 75}]");
    const auto compact = effects.front()->describe(EffectDescriptionStyle::Compact);
    const auto full = effects.front()->describe(EffectDescriptionStyle::Full);
    CHECK(compact.find("單次受擊損失生命的最高值") != std::string::npos);
    CHECK(compact.find("75%") != std::string::npos);
    CHECK(full.find("首次命中後消耗") != std::string::npos);
    CHECK(full.find("各來源獨立記錄") != std::string::npos);
    CHECK(full.find("狀態槽") == std::string::npos);
    CHECK(full.find("太極") == std::string::npos);
}

TEST_CASE("All description rows retain complete prose for UI wrapping", "[chess][effects][description]")
{
    auto effects = configured(R"(
- {類型: 命中禁療減速, 持續幀數: 90}
- {類型: 命中回血, 生命: 20}
)");
    const auto rendered = describeGameplayEffects(effects, EffectDescriptionStyle::Full);
    REQUIRE(rendered.sections.size() == 1);
    REQUIRE(rendered.sections.front().blocks.size() == 2);
    CHECK(rendered.sections.front().blocks[0].rows[0].wrapping == DisplayTextWrapping::Prose);
    CHECK(rendered.sections.front().blocks[1].rows[0].breakBefore == EffectDescriptionSemanticBreak::Block);
    CHECK(effectDescriptionTextRows(rendered).size() == 2);
    CHECK(describeGameplayEffects({}, EffectDescriptionStyle::Full).sections.empty());
}

TEST_CASE("Ratio descriptions reflect the actual integer combat result", "[chess][effects][description][number]")
{
    using namespace KysChess::Battle;
    EffectUnitSnapshot owner;
    owner.maxHp = 100;
    owner.maxMp = 100;
    EffectEventData context;
    context.header.owner = &owner;

    struct Sample
    {
        std::string_view yaml;
        std::string_view descriptionFragment;
        int emptyResult{};
        int halfResult{};
        int fullResult{};
    };
    const Sample samples[]{
        {"[{類型: 失血固定承傷修正, 點數: -20}]", "依失血比例減少受到的攻擊傷害，最多20點", 0, -10, -20},
        {"[{類型: 失血百分比承傷修正, 百分比: -14}]", "依失血比例減少受到的攻擊傷害，最多14%", 0, -7, -14},
        {"[{類型: 失血百分比承傷修正, 百分比: -28}]", "依失血比例減少受到的攻擊傷害，最多28%", 0, -14, -28},
        {"[{類型: 內力比例技能增傷, 滿內增傷百分比: 35}]",
            "攻擊傷害隨內力比例提高，最多+35%", 100, 117, 135},
        {"[{類型: 失血固定承傷修正, 點數: 1}]", "依失血比例增加受到的攻擊傷害，最多1點", 0, 0, 1},
        {"[{類型: 失血百分比承傷修正, 百分比: 3}]", "依失血比例增加受到的攻擊傷害，最多3%", 0, 1, 3},
    };
    for (const auto& sample : samples)
    {
        INFO(sample.yaml);
        const auto effect = configured(sample.yaml).front();
        CHECK(effect->describe(EffectDescriptionStyle::Compact).find(sample.descriptionFragment) != std::string::npos);
        CHECK(effect->describe(EffectDescriptionStyle::Full).find(sample.descriptionFragment) != std::string::npos);
        const auto rules = effect->buildRules();
        const auto& amount = std::get<ModifyDamageAction>(rules.front().actions.front().value).amount;
        owner.hp = 100;
        owner.mp = 0;
        CHECK(BattleEffectSystem::evaluateNumber(amount, context, owner) == sample.emptyResult);
        owner.hp = 50;
        owner.mp = 50;
        CHECK(BattleEffectSystem::evaluateNumber(amount, context, owner) == sample.halfResult);
        owner.hp = 0;
        owner.mp = 100;
        CHECK(BattleEffectSystem::evaluateNumber(amount, context, owner) == sample.fullResult);
    }
}

TEST_CASE("Short compact descriptions preserve full explanations and area qualifiers", "[chess][effects][description]")
{
    auto effects = configured(R"(
- {類型: 出招全隊回內, 回復內力: 30}
- {類型: 目標周圍純粹傷害, 每星傷害: 100, 方形邊長: 5}
)");
    const auto rows = effectDescriptionTextRows(describeGameplayEffects(effects, EffectDescriptionStyle::Compact));
    REQUIRE(rows.size() == 2);
    CHECK(rows[0] == "出招：全隊回30內");
    CHECK(rows[1] == "出招：目標周圍方形邊長5格，每星100純粹傷害");
    CHECK(effects[0]->describe(EffectDescriptionStyle::Full) == "出招時全隊回復30內力");
    CHECK(effects[1]->describe(EffectDescriptionStyle::Full).find("同次出招對每名目標最多生效一次") != std::string::npos);
}
