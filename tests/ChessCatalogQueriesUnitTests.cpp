#include "ChessCatalogQueries.h"
#include "ChessCharacterPresentation.h"
#include "ChessTalentUi.h"
#include "ChessGameSessionTestHelpers.h"
#include "ChessUiCommon.h"
#include "battle/BattleCastSystem.h"
#include "battle/BattleCombatIntent.h"
#include "battle/BattleEffectCommandSystem.h"
#include "battle/BattleRuntimeRules.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <iterator>
#include <ranges>

using namespace KysChess;

namespace
{

GameplayEffect attributeDefinition(BattleAttribute attribute, int amount)
{
    const auto name = attribute == BattleAttribute::Attack ? "攻擊加成"
        : attribute == BattleAttribute::Defence ? "防禦加成"
        : attribute == BattleAttribute::Speed ? "速度加成" : "生命上限加成";
    const auto catalog = gameplayEffectCatalog();
    const auto found = std::ranges::find(catalog, name, &GameplayEffectRegistration::name);
    REQUIRE(found != catalog.end());
    const std::array values{amount};
    return found->create(values);
}

EffectRule attributeRule(BattleAttribute attribute, int amount)
{
    auto rule = attributeDefinition(attribute, amount)->buildRules().front();
    rule.id = EffectRuleId{static_cast<std::uint64_t>(attribute) + 1};
    return rule;
}

ChessGameContent catalogContent(Battle::BattleAttackForm attackForm = Battle::BattleAttackForm::Ranged, bool twoAbilities = false, bool rangeEffects = false)
{
    ChessGameContentData data;
    data.attackTags.melee.guardFrames = 31;
    data.attackTags.melee.guardReductionPct = 17;
    data.balance.starHPMult = 2.0;
    data.balance.starAtkMult = 1.5;
    data.balance.starDefMult = 1.25;
    data.balance.starMartialMult = 1.0;
    data.balance.starSpdMult = 1.0;
    data.balance.fightWinGrowthHP = 10;
    data.balance.fightWinGrowthAtk = 2;
    data.balance.fightWinGrowthDef = 3;
    data.balance.fightWinGrowthWeapon = 4;
    data.balance.fightWinGrowthSpeed = 5;
    data.balance.talents.emplace(ChessTalentId::Gambler,
        ChessTalentDefinition{.luckChancePerStack = 15, .luckStackCap = 8});

    ChessRoleDefinition role;
    role.ID = 10;
    role.Name = "共用查詢棋子";
    role.Cost = 2;
    role.MaxHP = 100;
    role.MaxMP = 80;
    role.Attack = 20;
    role.Defence = 12;
    role.Speed = 9;
    role.Fist = 7;
    role.MagicID[0] = twoAbilities ? 101 : 100;
    role.MagicPower[0] = 30;
    role.MagicID[1] = 100;
    role.MagicPower[1] = 45;
    role.MagicID[2] = 100;
    role.MagicPower[2] = 60;
    data.roles.emplace(role.ID, role);

    ChessMagicDefinition magic;
    magic.ID = 100;
    magic.Name = "共用掌法";
    magic.AttackForm = attackForm;
    magic.SelectDistance = 4;
    data.magics.emplace(magic.ID, magic);
    if (twoAbilities)
    {
        auto normal = magic;
        normal.ID = 101;
        data.magics.emplace(normal.ID, normal);
    }

    ChessMagicEffectDefinition magicEffects;
    magicEffects.magicId = magic.ID;
    magicEffects.name = magic.Name;
    magicEffects.rules = {
        attributeRule(BattleAttribute::Attack, 4),
        attributeRule(BattleAttribute::Speed, 5),
    };
    magicEffects.effects = {
        attributeDefinition(BattleAttribute::Attack, 4),
        attributeDefinition(BattleAttribute::Speed, 5),
    };
    if (twoAbilities)
    {
        auto normal = magicEffects;
        normal.magicId = 101;
        data.magicEffects.push_back(std::move(normal));
    }
    data.magicEffects.push_back(std::move(magicEffects));

    ChessItemDefinition item;
    item.id = 500;
    item.equipType = 0;
    item.name = "共用寶劍";
    data.items.emplace(item.id, item);
    data.equipment.push_back({
        item.id,
        2,
        0,
        {attributeRule(BattleAttribute::Defence, 7)},
        {CountsAsComboRule{"共用羈絆"}},
        {attributeDefinition(BattleAttribute::Defence, 7)},
    });
    data.equipmentSynergies.push_back({
        {role.ID},
        item.id,
        {attributeRule(BattleAttribute::Speed, 5)},
        {CountsAsComboRule{"角色羈絆"}},
        {attributeDefinition(BattleAttribute::Speed, 5)},
    });

    ComboDef combo;
    combo.id = 3;
    combo.iconId = 13;
    combo.name = "共用羈絆";
    combo.memberRoleIds = {role.ID};
    combo.thresholds.push_back({
        1,
        "啟動",
        {attributeRule(BattleAttribute::Attack, 10)},
        {},
        {attributeDefinition(BattleAttribute::Attack, 10)},
    });
    data.combos.push_back(std::move(combo));

    ComboDef hiddenCombo;
    hiddenCombo.id = 4;
    hiddenCombo.iconId = 14;
    hiddenCombo.name = "隱藏羈絆";
    hiddenCombo.isNpcOnly = true;
    hiddenCombo.memberRoleIds = {role.ID};
    hiddenCombo.thresholds.push_back({1, "隱藏門檻", {}, {}, {attributeDefinition(BattleAttribute::Attack, 99)}});
    data.combos.push_back(std::move(hiddenCombo));

    NeigongDef neigong;
    neigong.magicId = 700;
    neigong.itemId = 701;
    neigong.tier = 3;
    neigong.name = "共用內功";
    neigong.rules.push_back(attributeRule(BattleAttribute::MaxHp, 30));
    neigong.effects.push_back(attributeDefinition(BattleAttribute::MaxHp, 30));
    data.neigong.push_back(std::move(neigong));

    ChessBattleMapDefinition map;
    map.id = 900;
    map.name = "共用戰場";
    data.battleMaps.emplace(map.id, std::move(map));

    BalanceConfig::ChallengeDef challenge;
    challenge.name = "共用遠征";
    challenge.description = "共用描述";
    challenge.enemies.push_back({role.ID, 2, item.id});
    challenge.rewards.push_back({BalanceConfig::ChallengeRewardType::Gold, 9});
    data.balance.challenges.push_back(std::move(challenge));
    if (rangeEffects)
    {
        data.magics.at(100).AttackForm = Battle::BattleAttackForm::Melee;
        data.magics.at(101).AttackForm = Battle::BattleAttackForm::Melee;
        data.magicEffects.back().rules.push_back({.id = EffectRuleId{54}, .event = EffectEvent::CastPlanned,
            .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Ranged}}}});
        data.equipment.front().rules.push_back({.id = EffectRuleId{51}, .event = EffectEvent::CastPlanned,
            .conditions = {IsUltimateCondition{false}},
            .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Melee}}}});
        data.equipmentSynergies.front().rules.push_back({.id = EffectRuleId{52}, .event = EffectEvent::CastPlanned,
            .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Ranged,
                .projectileSpeedPct = 200, .selectDistanceOverride = 5}}}});
        data.combos.front().thresholds.front().rules.push_back({.id = EffectRuleId{53}, .event = EffectEvent::CastPlanned,
            .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Ranged,
                .projectileSpeedPct = 300, .selectDistanceOverride = 7}}}});
    }
    return ChessGameContent(std::move(data));
}

}  // namespace

TEST_CASE("catalog queries keep map identity and stat scopes authoritative", "[chess][catalog][queries]")
{
    const auto content = catalogContent();
    CHECK(chessBattleMapDisplayName(content, 900) == "共用戰場");
    CHECK(chessBattleMapDisplayName(content, 901) == "戰場 901");

    PreparedChessBattleUnit unit;
    unit.roleId = 10;
    unit.tier = 2;
    unit.star = 2;
    unit.fightsWon = 3;
    unit.weaponItemId = 500;
    const auto baseline = chessPreparedUnitBaselineStats(content, unit);
    CHECK(baseline.maxHp == 530);
    CHECK(baseline.attack == 71);
    CHECK(baseline.defence == 46);
    CHECK(baseline.speed == 33);
    CHECK(baseline.sword == 27);
}

TEST_CASE("catalog role and equipment metadata preserve normalized semantics", "[chess][catalog][metadata]")
{
    const auto content = catalogContent();
    const auto role = chessRoleMetadata(content, 10);
    REQUIRE(role.abilities.size() == 2);
    const auto& normal = role.abilities.front();
    const auto& ultimate = role.abilities.back();
    CHECK_FALSE(normal.ultimate);
    CHECK(normal.powerByStar == std::vector<ChessAbilityStarPower>{{1, 30}, {2, 60}});
    CHECK(normal.effects.sections.empty());
    CHECK(ultimate.ultimate);
    CHECK(ultimate.powerByStar == std::vector<ChessAbilityStarPower>{{1, 45}, {2, 60}});
    CHECK(ultimate.shape == "piercing");
    CHECK(ultimate.geometry.text.starts_with("物理傷害，直線貫穿"));
    CHECK(ultimate.geometry.text.contains("追加3擊，每擊35%威力"));
    CHECK(ultimate.effectNote.empty());
    CHECK(joinEffectDescriptionRows(ultimate.effects).contains("攻擊+4"));
    CHECK(joinEffectDescriptionRows(ultimate.effects).contains("速度+5"));
    CHECK(role.combos == std::vector<std::string>{"共用羈絆", "隱藏羈絆"});

    const auto equipment = chessEquipmentMetadata(content, 500);
    CHECK(effectDescriptionTextRows(equipment.specialEffects)
        == std::vector<std::string>{"防禦+7"});
    REQUIRE(equipment.specialEffects.sections.size() == 1);
    REQUIRE(equipment.specialEffects.sections[0].blocks.size() == 1);
    REQUIRE(equipment.specialEffects.sections[0].blocks[0].rows.size() == 1);
    const auto& specialEffectRow = equipment.specialEffects.sections[0].blocks[0].rows[0];
    CHECK(specialEffectRow.kind == EffectDescriptionRowKind::Prose);
    CHECK(specialEffectRow.text == "防禦+7");
    CHECK(specialEffectRow.indent == 0);
    CHECK(specialEffectRow.breakBefore == EffectDescriptionSemanticBreak::None);
    CHECK(equipment.countsAsCombos == std::vector<std::string>{"共用羈絆"});
    REQUIRE(equipment.characterBonuses.size() == 1);
    CHECK(equipment.characterBonuses.front().roleIds == std::vector<int>{10});
    CHECK(equipment.characterBonuses.front().roles == std::vector<std::string>{"共用查詢棋子"});
    CHECK(effectDescriptionTextRows(equipment.characterBonuses.front().effects)
        == std::vector<std::string>{"速度+5"});
    CHECK(equipment.characterBonuses.front().countsAsCombos == std::vector<std::string>{"角色羈絆"});
}

TEST_CASE("catalog combo and challenge metadata retain provenance and ordering", "[chess][catalog][metadata]")
{
    const auto content = catalogContent();
    ResolvedChessComboContribution contribution;
    contribution.roleId = 10;
    contribution.unitIds = {41};
    contribution.countedStar = 2;
    contribution.physicalPoints = 1;
    contribution.starBonusPoints = 1;
    contribution.naturalMember = true;
    contribution.equipmentItemIds = {500};
    const auto combo = chessComboMetadata(
        content,
        content.combos().front(),
        1,
        2,
        0,
        -1,
        {contribution});
    REQUIRE(combo.contributions.size() == 1);
    CHECK(combo.contributions.front().equipmentSources.front().name == "共用寶劍");
    CHECK(combo.contributions.front().explanation.contains("不重複加點"));
    CHECK(combo.contributions.front().explanation.contains("2★另提供 1 點"));

    const auto challenge = chessChallengeMetadata(content, content.balance().challenges.front());
    CHECK(challenge.name == "共用遠征");
    CHECK(challenge.summaryDescription.contains("1 名敵人"));
    REQUIRE(challenge.enemies.size() == 1);
    REQUIRE(challenge.enemies.front().weapon);
    CHECK(challenge.enemies.front().weapon->name == "共用寶劍");
    CHECK(challenge.rewards == std::vector<std::string>{"獲取9金幣"});
}

TEST_CASE("equipment panel excludes SQLite bonuses and retains compact configured effects",
          "[chess][catalog][effects][panel-text]")
{
    const auto content = catalogContent();
    const auto rows = panelTextRowsForEquipment(chessEquipmentMetadata(content, 500, EffectDescriptionStyle::Compact));
    std::string text;
    for (const auto& row : rows) text += row.text + "\n";
    CHECK_FALSE(text.contains("基礎屬性"));
    CHECK_FALSE(text.contains("生命+25"));
    CHECK_FALSE(text.contains("攻擊+8"));
    CHECK_FALSE(text.contains("御劍+6"));
    CHECK(text.contains("防禦+7"));
    CHECK(text.contains("裝備者計作「共用羈絆」羈絆成員"));
    CHECK(text.contains("共用查詢棋子專屬"));
    CHECK(text.contains("裝備者計作「角色羈絆」羈絆成員"));
    CHECK(text.contains("速度+5"));
}

TEST_CASE("equipment hover uses configured effects and marks recipient-only bonuses after wrapping",
          "[chess][catalog][effects][panel-text]")
{
    const auto content = catalogContent();
    const auto metadata = chessEquipmentMetadata(content, 500);
    for (const auto recipient : {std::optional<int>{}, std::optional{10}, std::optional{20}})
    {
        const auto rows = panelTextRowsForEquipment(metadata, recipient);
        REQUIRE(rows.size() == 6);
        CHECK(rows[0].tone == PanelTextTone::Heading);
        CHECK(rows[1].text == "防禦+7");
        CHECK(rows[1].tone == PanelTextTone::Effect);
        CHECK(rows[2].tone == PanelTextTone::Combo);
        const bool applicable = recipient != 20;
        CHECK(rows[3].tone == (applicable ? PanelTextTone::Exclusive : PanelTextTone::Inactive));
        CHECK(rows[4].tone == (applicable ? PanelTextTone::Combo : PanelTextTone::Inactive));
        CHECK(rows[5].tone == (applicable ? PanelTextTone::Exclusive : PanelTextTone::Inactive));
        CHECK(rows[3].text.contains("（適用）") == (recipient == 10));
        CHECK(rows[3].text.contains("（不適用）") == (recipient == 20));

        std::string text;
        for (const auto& row : rows) text += row.text;
        CHECK_FALSE(text.contains("攻擊+8"));
        CHECK_FALSE(text.contains("生命+25"));
        CHECK(text.contains("速度+5"));
        // 長專屬標題及羈絆規則換行後，仍須保留適用性與語意色彩。
        const auto layout = layoutPanelText(rows, 112, 17);
        CHECK(layout.lines.size() > rows.size());
        for (const auto& line : layout.lines) CHECK(line.tone == rows[line.sourceRow].tone);
    }
}

TEST_CASE("public effect catalog covers player rules by source and excludes NPC combos",
          "[chess][catalog][effects]")
{
    const auto content = catalogContent();
    const auto catalog = chessEffectCatalog(content);

    REQUIRE(catalog.size() == 8);
    CHECK(std::ranges::count(catalog, ChessEffectCatalogSource::Magic,
              &ChessEffectCatalogEntry::source)
        == 2);
    CHECK(std::ranges::count(catalog, ChessEffectCatalogSource::Equipment,
              &ChessEffectCatalogEntry::source)
        == 2);
    CHECK(std::ranges::count(catalog, ChessEffectCatalogSource::EquipmentSynergy,
              &ChessEffectCatalogEntry::source)
        == 2);
    CHECK(std::ranges::count(catalog, ChessEffectCatalogSource::Neigong,
              &ChessEffectCatalogEntry::source)
        == 1);
    CHECK(std::ranges::count(catalog, ChessEffectCatalogSource::ComboThreshold,
              &ChessEffectCatalogEntry::source)
        == 1);

    CHECK(catalog[0].sourceName == "共用掌法");
    CHECK(catalog[0].ruleOrdinal == 1);
    CHECK(catalog[0].sourceRuleCount == 2);
    CHECK(catalog[1].ruleOrdinal == 2);
    // 圖示依來源 ID 解析，戰鬥與整備規則皆須保留相同來源。
    for (const auto& entry : catalog)
    {
        switch (entry.source)
        {
        case ChessEffectCatalogSource::Magic: CHECK(entry.sourceId == 100); break;
        case ChessEffectCatalogSource::Equipment:
        case ChessEffectCatalogSource::EquipmentSynergy: CHECK(entry.sourceId == 500); break;
        case ChessEffectCatalogSource::Neigong: CHECK(entry.sourceId == 700); break;
        case ChessEffectCatalogSource::ComboThreshold: CHECK(entry.sourceId == 3); break;
        }
    }
    CHECK(joinEffectDescriptionRows(catalog[0].effects).contains("攻擊+4"));

    const auto synergy = std::ranges::find(
        catalog,
        ChessEffectCatalogSource::EquipmentSynergy,
        &ChessEffectCatalogEntry::source);
    REQUIRE(synergy != catalog.end());
    CHECK(synergy->sourceName == "共用寶劍");
    CHECK(synergy->sourceContext.contains("共用查詢棋子專屬"));
    CHECK(effectDescriptionTextRows(synergy->effects)
        == std::vector<std::string>{"速度+5"});

    const auto combo = std::ranges::find(
        catalog,
        ChessEffectCatalogSource::ComboThreshold,
        &ChessEffectCatalogEntry::source);
    REQUIRE(combo != catalog.end());
    CHECK(combo->sourceName == "共用羈絆 · 啟動");
    CHECK(combo->sourceContext.contains("1人門檻"));
    CHECK(chessEffectCatalogSourceLabel(combo->source) == std::string_view{"羈絆"});
    CHECK(std::ranges::any_of(catalog, [](const auto& entry) {
        return joinEffectDescriptionRows(entry.effects).contains("計作「共用羈絆」");
    }));
    CHECK(std::ranges::any_of(catalog, [](const auto& entry) {
        return joinEffectDescriptionRows(entry.effects).contains("計作「角色羈絆」");
    }));
}

TEST_CASE("character presentation preserves owned equipment growth and preview context", "[chess][ui][catalog]")
{
    const auto content = catalogContent();
    ChessSessionState state;
    ChessSessionPiece piece;
    piece.instanceId = 1;
    piece.roleId = 10;
    piece.star = 2;
    piece.fightsWon = 3;
    piece.luckStacks = 4;
    piece.weaponInstanceId = 2;
    piece.deployed = true;
    state.talent = ChessTalentId::Gambler;
    state.roster.emplace(piece.instanceId, piece);
    ChessEquipmentInstance equipment;
    equipment.instanceId = 2;
    equipment.itemId = 500;
    state.equipmentInventory.emplace(equipment.instanceId, equipment);

    const auto owned = buildChessCharacterPresentation(content, state, 10, 2, 1);
    CHECK(owned.stats == chessPieceStats(content, piece));
    CHECK(owned.stats.maxHp == 530);
    CHECK(owned.stats.attack == 71);
    CHECK(owned.context == "出戰中");
    REQUIRE(owned.growthSummary);
    CHECK(owned.growthSummary->fightsWon == 3);
    CHECK(owned.growthSummary->luckStacks == 4);
    CHECK(owned.growthSummary->luckChance == 60);
    CHECK(owned.growthSummary->showLuck);
    CHECK(owned.growthSummary->stats.maxHp == 30);
    CHECK(owned.growthSummary->stats.attack == 6);
    CHECK(owned.equipment[0].title == "共用寶劍");
    CHECK(owned.equipment[0].imageId == 500);
    CHECK(owned.equipment[1].value.empty());
    CHECK(owned.equipment[1].title == "防具");
    REQUIRE(owned.abilities.size() == 2);
    CHECK_FALSE(owned.abilities.front().ultimate);
    CHECK(owned.abilities.front().value == "60");
    CHECK(owned.abilities.back().ultimate);
    CHECK(owned.abilities.back().value == "60");
    REQUIRE(owned.synergies.size() == 1);
    CHECK(owned.synergies.front().title == "共用羈絆");

    const auto shop = buildChessCharacterPresentation(content, state, 10, 1, -1, ChessCharacterContext::Shop);
    const auto catalogue = buildChessCharacterPresentation(content, state, 10);
    CHECK(shop.stats == catalogue.stats);
    CHECK(shop.context == "商店預覽");
    CHECK_FALSE(shop.growthSummary);
    CHECK_FALSE(catalogue.growthSummary);
    CHECK(catalogue.context == "圖鑑預覽");
    CHECK(shop.stats == chessRoleStats(*content.role(10), content, 1, 0));
    CHECK(shop.equipment[0].id == -1);
    CHECK(shop.star == 1);
    CHECK(owned.star == 2);
    state.talent = ChessTalentId::DivineArms;
    state.roster.at(1).luckStacks = 0;
    const auto ordinary = buildChessCharacterPresentation(content, state, 10, 2, 1);
    REQUIRE(ordinary.growthSummary);
    CHECK_FALSE(ordinary.growthSummary->showLuck);
    CHECK(ordinary.growthSummary->fightsWon == 3);

    auto upgradedPiece = piece;
    upgradedPiece.star = 3;
    const auto upgrade = buildChessCharacterPresentation(content, state, 10, 3, 1);
    CHECK(upgrade.context == "升星預覽");
    CHECK(upgrade.stats == chessPieceStats(content, upgradedPiece));
    CHECK(state.roster.at(1).star == 2);
}

TEST_CASE("Skill descriptions distinguish wave reach, native chains and a ranged conversion", "[chess][catalog]")
{
    using enum Battle::BattleAttackForm;
    ChessMagicDefinition magic;
    magic.ID = 22;
    magic.AttackForm = Ranged;
    magic.SelectDistance = 4;
    magic.BattleProjectileSpeedPct = 180;
    ChessGameContentData data;
    data.attackTags.ring.travelDecayPct = 67;
    data.attackTags.chain.normalBounces = 3;
    data.attackTags.chain.ultimateBounces = 4;
    data.attackTags.chain.bounceRangePixels = 173;
    data.attackTags.chain.normalFalloffPct = 12;
    data.attackTags.chain.ultimateFalloffPct = 7;
    ChessMagicEffectDefinition radiusBonus;
    radiusBonus.magicId = 24;
    radiusBonus.rules.push_back({.event = EffectEvent::CastPlanned,
        .actions = {{.value = ModifyCastAction{.travelPct = 120}}}});
    data.magicEffects.push_back(std::move(radiusBonus));
    ChessMagicEffectDefinition conversion;
    conversion.magicId = 23;
    conversion.rules.push_back({.event = EffectEvent::CastPlanned,
        .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Ranged}}}});
    data.magicEffects.push_back(std::move(conversion));
    const ChessGameContent content(std::move(data));
    magic.AttackForm = Ring;
    const auto ring = chessAbilityMetadata(content, magic, {});
    CHECK(ring.shape == "ring_wave");
    CHECK(chessAttackFormLabel(ring.form) == std::string_view("環形"));
    CHECK(ring.geometry.text.contains("向外擴散約218像素"));
    CHECK(ring.geometry.text.contains("威力漸降至33%"));
    const auto ultimateRing = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Compact, true);
    CHECK(ultimateRing.geometry.text.contains("向外擴散約272像素"));
    CHECK(ultimateRing.geometry.text.contains("威力漸降至33%"));
    CHECK(ultimateRing.geometry.text.contains("主擊威力+30%"));
    auto expandedRingMagic = magic;
    expandedRingMagic.ID = 24;
    const auto expandedRing = chessAbilityMetadata(content, expandedRingMagic, {}, EffectDescriptionStyle::Compact, true);
    CHECK(expandedRing.geometry.text.contains("向外擴散約330像素"));
    magic.AttackForm = Fan;
    const auto fan = chessAbilityMetadata(content, magic, {});
    CHECK(fan.shape == "fan_wave");
    CHECK(chessAttackFormLabel(fan.form) == std::string_view("扇形"));
    CHECK(fan.geometry.text.contains("向前掃"));
    const auto ultimateFan = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Compact, true);
    CHECK(ultimateFan.geometry.text.contains("向前掃約428像素"));
    CHECK(ultimateFan.geometry.text.contains("威力漸降至70%"));
    magic.AttackForm = Chain;
    const auto normalChain = chessAbilityMetadata(content, magic, {});
    CHECK(normalChain.shape == "conduction");
    CHECK(normalChain.geometry.text.contains("最多3跳，威力每跳累減12個百分點"));
    const auto piercingChain = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Compact, true);
    const PanelTextSourceRow chainRow{.text = piercingChain.geometry.text, .wrapping = DisplayTextWrapping::Prose,
        .terms = piercingChain.geometry.terms};
    const auto chainLayout = layoutPanelText(std::span(&chainRow, 1), 326, ChessUiStyle::Type::body, true);
    REQUIRE(chainLayout.lines.size() <= 4);
    CHECK(piercingChain.geometry.text.contains("跳向173像素內最近的未命中敵人"));
    magic.AttackForm = Melee;
    const auto melee = chessAbilityMetadata(content, magic, {});
    CHECK(melee.shape == "melee");
    CHECK_FALSE(melee.geometry.text.contains("遠程化"));
    auto drainsMp = magic;
    drainsMp.HurtType = 1;
    const auto drain = chessAbilityMetadata(content, drainsMp, {});
    CHECK(drain.geometry.text.starts_with("扣除內力"));
    CHECK_FALSE(drain.geometry.text.contains("近戰護身"));
    magic.ID = 23;
    const auto converted = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Compact, true);
    CHECK(converted.form == Ranged);
    CHECK(converted.shape == "piercing");
    CHECK(converted.selectDistance == Battle::DefaultForcedRangedSelectDistance);
    CHECK(converted.geometry.text.starts_with("物理傷害，直線貫穿"));
    const auto fullConverted = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Full, true);
    CHECK(fullConverted.geometry.text == converted.geometry.text);
}

TEST_CASE("chess pool ranged normals require a ranged ultimate at every star", "[chess][catalog]")
{
    using enum Battle::BattleAttackForm;
    ChessGameContentData data;
    const std::array forms{Chain, Ranged, Fan, Melee, Ring, Fan};
    for (std::size_t index = 0; index < forms.size(); ++index)
    {
        ChessMagicDefinition magic;
        magic.ID = static_cast<int>(index) + 1;
        magic.Name = std::format("武功{}", magic.ID);
        magic.AttackForm = index == 5 ? Melee : forms[index];
        data.magics.emplace(magic.ID, std::move(magic));
    }
    data.magicEffects.push_back({.magicId = 6, .rules = {{.id = EffectRuleId{1},
        .event = EffectEvent::CastPlanned, .actions = {{.value = ModifyCastAction{.rangeMode = CastRangeMode::Ranged}}}}}});

    ChessRoleDefinition mismatched;
    mismatched.ID = 10;
    mismatched.Name = "測試棋子";
    for (int star = 1; star <= 3; ++star)
    {
        const int slot = RoleSave::getMagicSlotStart(star);
        mismatched.MagicID[slot] = star == 2 ? 5 : 4;
        mismatched.MagicPower[slot] = 200;
        mismatched.MagicID[slot + 1] = star;
        mismatched.MagicPower[slot + 1] = 100;
    }
    data.roles.emplace(mismatched.ID, mismatched);
    auto converted = mismatched;
    converted.ID = 11;
    for (int star = 1; star <= 3; ++star)
        converted.MagicID[RoleSave::getMagicSlotStart(star)] = 6;
    data.roles.emplace(converted.ID, converted);

    data.poolRoleIds = {converted.ID};
    CHECK(validateChessPoolAttackForms(ChessGameContent(data), {}));
    data.poolRoleIds.push_back(mismatched.ID);
    ChessDiagnosticCollector diagnostics;
    CHECK_FALSE(validateChessPoolAttackForms(ChessGameContent(std::move(data)), diagnostics.sink()));
    REQUIRE(diagnostics.diagnostics().size() == 3);
    CHECK(diagnostics.diagnostics()[0].message.contains("連鎖"));
    CHECK(diagnostics.diagnostics()[1].message.contains("環形"));
    CHECK(diagnostics.diagnostics()[2].message.contains("扇形"));
}

TEST_CASE("character inspector uses chess attacks and limits effects to the ultimate", "[chess][ui][catalog]")
{
    using enum Battle::BattleAttackForm;
    for (const auto style : {Melee, Ranged})
    {
        const auto content = catalogContent(style, true);
        const auto character = buildChessCharacterPresentation(content, {}, 10);
        REQUIRE(character.abilities.size() == 2);
        CHECK(character.abilities[0].attackForm == style);
        CHECK_FALSE(character.abilities[0].ultimate);
        CHECK(character.abilities[0].details.empty());
        CHECK(character.abilities[1].ultimate);
        REQUIRE_FALSE(character.abilities[1].details.empty());
        const auto compact = chessAbilitiesForRoleStar(content, *content.role(10), 1, EffectDescriptionStyle::Compact);
        const auto effectRows = effectDescriptionTextRows(compact.back().effects);
        REQUIRE_FALSE(effectRows.empty());
        CHECK(character.abilities[1].details.front().text == effectRows.front());
        const int reach = style == Melee ? 99 : 306;
        for (const auto& ability : character.abilities)
        {
            CHECK(ability.attackReachPixels == reach);
            CHECK_FALSE(ability.tooltip.contains("出招距離"));
            CHECK(ability.attackGeometry.text.contains("近戰護身") == (style == Melee));
            const PanelTextSourceRow geometry{.text = ability.attackGeometry.text, .spacingAfter = 5,
                .wrapping = DisplayTextWrapping::Prose, .terms = ability.attackGeometry.terms};
            const auto layout = layoutPanelText(std::span(&geometry, 1), 280, 18, true);
            CHECK(std::ranges::contains(layout.terms, ChessTerm::PhysicalDamage));
            if (style == Melee)
            {
                CHECK(geometry.text.contains("獲0.52秒近戰護身"));
                CHECK(geometry.text.contains("物理傷害降低17%"));
                CHECK(std::ranges::contains(layout.terms, ChessTerm::MeleeGuard));
                CHECK(std::ranges::any_of(layout.lines, [](const PanelTextPhysicalLine& line)
                {
                    return std::ranges::any_of(line.terms, [&](const ChessTermSpan& span)
                    {
                        return span.topic == ChessGlossaryTopic{ChessDurationLink{31}}
                            && line.text.substr(span.start, span.end - span.start) == "0.52秒";
                    });
                }));
            }
            CHECK_FALSE(ability.tooltip.contains(';'));
            CHECK_FALSE(ability.tooltip.contains("；"));
        }
        if (style == Ranged)
        {
            CHECK(character.abilities[0].attackGeometry.text.contains("直線貫穿"));
            const auto& attack = character.abilities[1].attackGeometry;
            CHECK(attack.text.contains("追加3擊，每擊35%威力"));
            const PanelTextSourceRow geometry{.text = attack.text, .spacingAfter = 5,
                .wrapping = DisplayTextWrapping::Prose, .terms = attack.terms};
            const auto layout = layoutPanelText(std::span(&geometry, 1), 328, ChessUiStyle::Type::body, true);
            std::string joined;
            for (const auto& line : layout.lines) joined += line.text;
            CHECK(joined == geometry.text);
            CHECK(layout.lines.back().text.ends_with("每擊35%威力"));
            CHECK(std::ranges::contains(layout.terms, ChessTerm::Pierce));
        }
        for (const auto& ability : character.abilities)
            for (const auto& row : ability.details)
            {
                CHECK_FALSE(row.text.contains("內力消耗"));
                CHECK_FALSE(row.text.contains("格內"));
                CHECK_FALSE(row.text.contains("沒有額外配置"));
            }
        REQUIRE(character.synergies.size() == 1);
        CHECK_FALSE(character.synergies[0].tooltip.empty());
        CHECK(character.synergies[0].id == content.combos().front().id);
    }
}

TEST_CASE("attack form previews honor equipment and active combo casting priority", "[chess][ui][catalog]")
{
    using enum Battle::BattleAttackForm;
    const auto content = catalogContent(Melee, true, true);
    const auto catalog = chessRoleMetadata(content, 10);
    const auto normal = std::ranges::find_if(catalog.abilities, [](const auto& ability) {
        return ability.magicId == 100 && !ability.ultimate;
    });
    const auto ultimate = std::ranges::find(catalog.abilities, true, &ChessAbilityMetadata::ultimate);
    REQUIRE(normal != catalog.abilities.end());
    REQUIRE(ultimate != catalog.abilities.end());
    CHECK(normal->form == Melee);
    CHECK(ultimate->form == Ranged);
    CHECK(ultimate->selectDistance == Battle::DefaultForcedRangedSelectDistance);

    ChessSessionState state;
    state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = 10, .weaponInstanceId = 2});
    state.equipmentInventory.emplace(2, ChessEquipmentInstance{.instanceId = 2, .itemId = 500});
    const auto equipped = buildChessCharacterPresentation(content, state, 10, 1, 1);
    REQUIRE(equipped.abilities.size() == 2);
    CHECK(equipped.abilities.front().attackForm == Melee);
    CHECK(equipped.abilities.back().attackForm == Ranged);
    CHECK(*equipped.abilities.back().attackReachPixels < ultimate->attackReachPixels);

    state.roster.at(1).deployed = true;
    const auto deployed = buildChessCharacterPresentation(content, state, 10, 1, 1);
    CHECK(deployed.abilities.front().attackForm == Ranged);
    CHECK(deployed.abilities.back().attackForm == Ranged);
    CHECK(*deployed.abilities.back().attackReachPixels > ultimate->attackReachPixels);
    CHECK(deployed.abilities.front().tooltip.contains("遠程"));

    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Standalone;
    prepared.units.push_back({.unitId = 1, .roleId = 10, .team = 0, .weaponItemId = 500, .tier = 2});
    const auto analysis = analyzePreparedChessBattle(prepared, content, kChessBattleFrameLimit);
    REQUIRE(analysis.units.size() == 1);
    REQUIRE(analysis.units.front().abilities.size() == 2);
    for (std::size_t i = 0; i < deployed.abilities.size(); ++i)
    {
        const auto& ability = analysis.units.front().abilities[i];
        CHECK(ability.form == deployed.abilities[i].attackForm);
        CHECK(ability.attackReachPixels == *deployed.abilities[i].attackReachPixels);
        CHECK(ability.selectDistance == 7);
    }
}

TEST_CASE("replacement projectile fans describe their hits without the base ranged follow-ups", "[chess][catalog]")
{
    ChessMagicDefinition magic;
    magic.ID = 22;
    magic.AttackForm = Battle::BattleAttackForm::Ranged;
    magic.SelectDistance = 4;
    ChessGameContentData data;
    data.magicEffects.push_back({.magicId = magic.ID, .rules = {{.id = EffectRuleId{1},
        .event = EffectEvent::CastPlanned, .actions = {{.value = ModifyAttackAction{
            .pattern = {.kind = AttackPatternKind::Fan, .projectileCount = 5, .spreadDegrees = 180},
            .strengthPct = 25, .through = true, .sameTargetHitLimit = 1}}}}}});
    const ChessGameContent content(std::move(data));
    const auto normal = chessAbilityMetadata(content, magic, {});
    CHECK(normal.geometry.text.contains("直線貫穿"));
    CHECK_FALSE(normal.geometry.text.contains("追加2擊"));
    const auto ultimate = chessAbilityMetadata(content, magic, {}, EffectDescriptionStyle::Full, true);
    CHECK(ultimate.form == Battle::BattleAttackForm::Ranged);
    CHECK(ultimate.shape == "piercing");
    CHECK(ultimate.geometry.text == "物理傷害，向前展開180度齊射，彈道可貫穿");
    CHECK_FALSE(ultimate.geometry.text.contains("追加3擊，每擊35%威力"));
}

TEST_CASE("Effect cards put sentence breaks on separate lines and keep glossary spans", "[chess][ui][panel-text]")
{
    RenderedEffectDescription description;
    appendStandaloneDescriptionRow(description, "獲得護盾。主擊命中：眩暈17幀；出招回復內力。");
    appendStandaloneDescriptionRow(description, "防禦+15");
    const auto rows = panelTextRowsForEffectDescription(description);
    REQUIRE(rows.size() == 2);
    const auto layout = layoutPanelText(rows, 326, ChessUiStyle::Type::body, true);
    REQUIRE(layout.lines.size() == 4);
    CHECK(layout.lines[0].text == "獲得護盾");
    CHECK(layout.lines[1].text == "主擊命中：眩暈17幀");
    CHECK(layout.lines[2].text == "出招回復內力");
    CHECK(layout.lines[3].text == "防禦+15");
    REQUIRE(layout.lines[1].terms.size() == 1);
    const auto& mark = layout.lines[1].terms.front();
    CHECK(mark.topic == ChessGlossaryTopic{ChessTerm::Stun});
    CHECK(layout.lines[1].text.substr(mark.start, mark.end - mark.start) == "眩暈");
}

TEST_CASE("Effect cards distinguish block, dodge and counterattack glossary links", "[chess][ui][glossary]")
{
    const std::string text = "格擋率+20%、閃避+30%、格擋反擊機率+15%";
    const auto terms = chessEffectTerms(text);
    REQUIRE(terms.size() == 3);
    CHECK(terms[0].topic == ChessGlossaryTopic{ChessTerm::Block});
    CHECK(text.substr(terms[0].start, terms[0].end - terms[0].start) == "格擋率");
    CHECK(terms[1].topic == ChessGlossaryTopic{ChessTerm::Dodge});
    CHECK(terms[2].topic == ChessGlossaryTopic{ChessTerm::BlockCounter});
}

TEST_CASE("effect pages retain every line and semantic color within their height", "[chess][ui][panel-text]")
{
    const std::vector<PanelTextSourceRow> rows{
        {.text = "特殊效果：", .fontSizeDelta = 2, .spacingAfter = 4, .tone = PanelTextTone::Heading},
        {.text = std::string(90, 'a'), .spacingAfter = 3, .tone = PanelTextTone::Effect},
        {.text = "測試角色專屬：", .spacingBefore = 12, .tone = PanelTextTone::Exclusive},
        {.text = std::string(120, 'b'), .indentUnits = 2, .tone = PanelTextTone::Exclusive},
    };
    for (const int width : {112, 336, 672})
    {
        const auto layout = layoutPanelText(rows, width, 18);
        const auto pages = paginatePanelText(layout, 76);
        REQUIRE(pages.size() > 1);
        std::size_t index{};
        for (const auto& page : pages)
            for (const auto& line : page)
            {
                REQUIRE(index < layout.lines.size());
                CHECK(line.text == layout.lines[index].text);
                CHECK(line.tone == layout.lines[index].tone);
                CHECK(line.indentPixels == layout.lines[index].indentPixels);
                CHECK(line.y >= 0);
                CHECK(line.y + line.fontSize <= 76);
                ++index;
            }
        CHECK(index == layout.lines.size());
    }
}

TEST_CASE("enemy character inspector shares equipment and skills while using enemy stats and synergies", "[chess][ui][catalog]")
{
    const auto content = catalogContent(Battle::BattleAttackForm::Ranged, true);
    const auto analysis = analyzeChessChallengeEnemies(content, content.balance().challenges.front());
    REQUIRE(analysis.units.size() == 1);
    const auto& unit = analysis.units.front();
    const auto enemy = buildChessBattleCharacterPresentation(content, unit, analysis.enemySynergies);

    ChessSessionState state;
    state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = 10, .star = 2, .weaponInstanceId = 2});
    state.equipmentInventory.emplace(2, ChessEquipmentInstance{.instanceId = 2, .itemId = 500});
    const auto owned = buildChessCharacterPresentation(content, state, 10, 2, 1);
    CHECK(enemy.stats == *unit.initializedCombatStats);
    CHECK(enemy.stats != owned.stats);
    CHECK_FALSE(enemy.showCost);
    CHECK(owned.showCost);
    CHECK_FALSE(enemy.growthSummary);
    CHECK(enemy.equipment[0].imageId == 500);
    CHECK(enemy.equipment[1].title == "防具");
    REQUIRE(enemy.equipment[0].details.size() == owned.equipment[0].details.size());
    for (int i = 0; i < static_cast<int>(enemy.equipment[0].details.size()); ++i)
        CHECK(enemy.equipment[0].details[i].text == owned.equipment[0].details[i].text);
    REQUIRE(enemy.abilities.size() == owned.abilities.size());
    for (int i = 0; i < static_cast<int>(enemy.abilities.size()); ++i)
    {
        CHECK(enemy.abilities[i].value == owned.abilities[i].value);
        CHECK(enemy.abilities[i].attackForm == owned.abilities[i].attackForm);
        REQUIRE(enemy.abilities[i].details.size() == owned.abilities[i].details.size());
        for (int j = 0; j < static_cast<int>(enemy.abilities[i].details.size()); ++j)
            CHECK(enemy.abilities[i].details[j].text == owned.abilities[i].details[j].text);
    }
    REQUIRE_FALSE(enemy.synergies.empty());
    for (const auto& entry : enemy.synergies)
    {
        const auto metadata = std::ranges::find(analysis.enemySynergies, entry.id, &ChessComboMetadata::comboId);
        REQUIRE(metadata != analysis.enemySynergies.end());
        CHECK(entry.active);
        CHECK(entry.value == chessComboCountWithoutStatus(*metadata));
        CHECK_FALSE(entry.tooltip.empty());
        CHECK(entry.imageGroup == "chess-synergies");
        CHECK(entry.imageId == (entry.id == 3 ? 13 : 14));
    }
    CHECK(std::ranges::any_of(enemy.synergies, [](const auto& entry) { return entry.id == 4; }));
    CHECK_FALSE(owned.synergies.front().active);
}

TEST_CASE("win growth breakdown includes the current contributing synergy without backbone amplification", "[chess][ui][catalog]")
{
    ChessGameContentData data;
    data.balance.starHPMult = 0.8;
    data.balance.starAtkMult = 0.5;
    data.balance.starDefMult = 0.25;
    data.balance.fightWinGrowthHP = 2.5;
    data.balance.fightWinGrowthAtk = 1;
    data.balance.fightWinGrowthDef = 1;
    data.balance.talents.emplace(ChessTalentId::Backbone,
        ChessTalentDefinition{.targetTier = 3});
    for (int id : {10, 20, 30})
    {
        ChessRoleDefinition role;
        role.ID = id;
        role.MaxHP = 101;
        role.Cost = 3;
        role.Attack = 20;
        role.Defence = 10;
        data.roles.emplace(id, role);
    }
    ComboDef combo{.id = 1, .name = "成長羈絆", .memberRoleIds = {10}};
    combo.thresholds = {{.count = 1, .managementRules = {FightWinGrowthRule{90, 90, 90}}},
        {.count = 2, .managementRules = {FightWinGrowthRule{4, 2, 3}}}};
    data.combos.push_back(combo);
    data.equipment.push_back({.itemId = 500, .managementRules = {CountsAsComboRule{"成長羈絆"}}});
    const ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    for (int id = 1; id <= 3; ++id)
        state.roster.emplace(id, ChessSessionPiece{.instanceId = id, .roleId = id * 10,
            .star = 2, .deployed = true, .fightsWon = 3});
    state.roster.at(2).weaponInstanceId = 5;
    state.equipmentInventory.emplace(5, ChessEquipmentInstance{.instanceId = 5, .itemId = 500, .assignedChessInstanceId = 2});

    const auto natural = chessPieceStatBreakdown(content, state, state.roster.at(1));
    CHECK(natural.fightWinGrowth.maxHp == 19);
    CHECK(natural.fightWinGrowth.attack == 9);
    CHECK(natural.fightWinGrowth.defence == 12);
    const auto transferred = chessPieceStatBreakdown(content, state, state.roster.at(2));
    CHECK(transferred.fightWinGrowth == natural.fightWinGrowth);
    const auto outsider = chessPieceStatBreakdown(content, state, state.roster.at(3));
    CHECK(outsider.fightWinGrowth.maxHp == 7);
    CHECK(outsider.fightWinGrowth.attack == 3);
    CHECK(outsider.fightWinGrowth.defence == 3);

    auto preview = state.roster.at(1);
    preview.fightsWon = 0;
    CHECK(chessPieceStatBreakdown(content, state, preview).fightWinGrowth == ChessCalculatedStats{});
    CHECK(chessStatDelta(natural.total, chessPieceStatBreakdown(content, state, preview).total) == natural.fightWinGrowth);
    preview = state.roster.at(1);
    preview.deployed = false;
    CHECK(chessPieceStatBreakdown(content, state, preview).fightWinGrowth == outsider.fightWinGrowth);
    state.talent = ChessTalentId::DivineArms;
    const auto ordinary = chessPieceStatBreakdown(content, state, state.roster.at(1));
    CHECK(ordinary.fightWinGrowth.maxHp == 19);
    CHECK(ordinary.fightWinGrowth.attack == 9);
    CHECK(ordinary.fightWinGrowth.defence == 12);
}

TEST_CASE("character synergy detail selects one threshold and distinguishes activation", "[chess][ui][catalog]")
{
    const ComboDef combo{.id = 8, .name = "測試羈絆", .iconId = 17};
    ChessComboMetadata metadata{.comboId = 8, .activeThresholdIndex = 1, .active = true, .progressCount = "4/6 ✓"};
    for (int count : {2, 4, 6})
    {
        ChessComboThresholdMetadata threshold{.requiredCount = count, .name = std::format("門檻{}", count)};
        appendStandaloneDescriptionRow(threshold.effects, std::format("效果{}", count));
        metadata.thresholds.push_back(threshold);
    }
    const auto active = chessCharacterSynergyEntry(combo, metadata);
    REQUIRE(active.details.size() == 2);
    CHECK(active.active);
    CHECK(active.details[0].text.contains("門檻4"));
    CHECK(active.details[0].tone == PanelTextTone::Effect);
    CHECK(active.details[1].text == "效果4");
    metadata.active = false;
    metadata.activeThresholdIndex = -1;
    metadata.progressCount = "1/2";
    const auto inactive = chessCharacterSynergyEntry(combo, metadata);
    REQUIRE(inactive.details.size() == 2);
    CHECK_FALSE(inactive.active);
    CHECK(inactive.details[0].text.contains("未啟動"));
    CHECK(inactive.details[1].text == "效果2");
    CHECK(inactive.details[1].tone == PanelTextTone::Inactive);
}

TEST_CASE("talent tables paginate long cells without shrinking or dropping text", "[chess][ui][catalog]")
{
    ChessTalentPresentation presentation;
    std::string effect;
    for (int i = 0; i < 80; ++i) effect += "長篇效果";
    presentation.facts.push_back({.category = "賭運", .label = "觸發條件", .value = effect, .kind = ChessTalentFactKind::Mechanic});
    for (const auto& [width, height, size] : std::array<std::array<int, 3>, 2>{{{334, 280, 18}, {672, 236, 26}}})
    {
        const auto pages = paginateChessTalentFacts(presentation, width, height, size);
        REQUIRE(pages.size() > 1);
        std::string recovered;
        for (const auto& page : pages)
        {
            const auto metrics = measureChessTalentFactTable(page, width, size);
            CHECK(metrics.fontSize == size);
            CHECK(metrics.height <= height);
            for (const auto& row : page.facts) recovered += row.value;
        }
        CHECK(recovered == effect);
    }
}

TEST_CASE("preparation attack speed includes loadout BattleInitialized speed bonuses and breakdown",
          "[chess][ui][catalog][b7]")
{
    ChessGameContentData data;
    data.balance.starHPMult = 1.0;
    data.balance.starAtkMult = 1.0;
    data.balance.starDefMult = 1.0;
    data.balance.starMartialMult = 1.0;
    data.balance.starSpdMult = 1.0;

    ChessRoleDefinition role;
    role.ID = 614;
    role.Name = "駿馬騎手";
    role.Cost = 1;
    role.MaxHP = 100;
    role.MaxMP = 100;
    role.Attack = 40;
    role.Defence = 20;
    role.Speed = 50;
    role.Sword = 60;
    role.MagicID[0] = 101;
    role.MagicPower[0] = 400;
    data.roles[role.ID] = role;

    ChessMagicDefinition magic;
    magic.ID = 101;
    magic.Name = "測試劍法";
    magic.MagicType = 2;
    magic.AttackForm = Battle::BattleAttackForm::Melee;
    data.magics[magic.ID] = magic;

    ChessItemDefinition mountItem;
    mountItem.id = 230;
    mountItem.name = "駿馬";
    data.items[mountItem.id] = mountItem;

    EquipmentDef mountDef;
    mountDef.itemId = 230;
    mountDef.tier = 1;
    mountDef.equipType = 1;
    mountDef.rules.push_back(attributeRule(BattleAttribute::Speed, 20));
    data.equipment.push_back(mountDef);

    EquipmentSynergyDef synergy;
    synergy.equipmentId = 230;
    synergy.roleIds = { 614 };
    synergy.rules.push_back(EffectRule{
        .id = EffectRuleId{ 99 },
        .event = EffectEvent::BattleInitialized,
        .actions = { EffectAction{ .value = ModifyAttributeAction{
            .attribute = BattleAttribute::AttackSpeed,
            .amount = EffectNumber{ .flat = 30 },
            .operation = AttributeOperation::PercentagePointAdd,
        } } },
    });
    data.equipmentSynergies.push_back(synergy);

    const ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.roster[1] = ChessSessionPiece{
        .instanceId = 1,
        .roleId = 614,
        .star = 1,
        .deployed = true,
        .armorInstanceId = 10,
    };
    state.equipmentInventory[10] = ChessEquipmentInstance{
        .instanceId = 10,
        .itemId = 230,
        .assignedChessInstanceId = 1,
    };

    const auto presentation = buildChessCharacterPresentation(
        content, state, 614, 1, 1, ChessCharacterContext::Owned);
    REQUIRE_FALSE(presentation.abilities.empty());
    const auto rules = Battle::makeHadesBattleRuntimeRules(50.0, 64, {});
    const int expectedInterval = Battle::battleActionCooldownFrames(
        rules.castConfig, Battle::BattleOperationType::Melee, 50 + 20, 60, 30);
    CHECK(presentation.abilities[0].attackSpeed == Catch::Approx(60.0 / expectedInterval));
    const auto& rows = presentation.abilities[0].attackSpeedDetails;
    REQUIRE(rows.size() == 4);
    REQUIRE(rows[0].terms.size() == 1);
    CHECK(rows[0].terms[0].topic == ChessGlossaryTopic{ChessDurationLink{expectedInterval}});
    CHECK(rows[2].text.contains("輕功 +0.28"));
    CHECK(rows[3].text == "加成 +30%");

    // Large valid flat + percent speed modifiers must widen before multiplying and not overflow int.
    CHECK(Battle::BattleEffectCommandSystem::antiComboAttributeValue({
        .baseValue = 50,
        .flatTotal = 3000,
        .percentTotal = 1'000'000,
    }) == 30'503'050);

    // DashAttack policy advertises dashAttackSpeed only for melee skills, not ranged skills.
    ChessGameContentData dashData;
    dashData.balance.starHPMult = 1.0;
    dashData.balance.starAtkMult = 1.0;
    dashData.balance.starDefMult = 1.0;
    dashData.balance.starMartialMult = 1.0;
    dashData.balance.starSpdMult = 1.0;
    ChessRoleDefinition dashRole;
    dashRole.ID = 700;
    dashRole.Name = "踏雪測試";
    dashRole.Cost = 1;
    dashRole.Speed = 50;
    dashRole.MagicID[0] = 201;
    dashRole.MagicPower[0] = 300;
    dashRole.MagicID[1] = 202;
    dashRole.MagicPower[1] = 500;
    dashData.roles[dashRole.ID] = dashRole;
    dashData.magics[201] = ChessMagicDefinition{ .ID = 201, .Name = "近戰招", .MagicType = 1, .SelectDistance = 1, .AttackForm = Battle::BattleAttackForm::Melee };
    dashData.magics[202] = ChessMagicDefinition{ .ID = 202, .Name = "遠程招", .MagicType = 2, .SelectDistance = 4, .AttackForm = Battle::BattleAttackForm::Ranged };
    const ChessGameContent dashContent(std::move(dashData));
    const EffectRule dashRule{
        .id = EffectRuleId{ 1 },
        .event = EffectEvent::CastPlanned,
        .actions = { EffectAction{ .value = ModifyCastAction{ .mobility = CastMobilityPolicy::DashAttack } } },
    };
    const std::array<EffectRule, 1> dashRules{ dashRule };
    ChessAbilityLoadout dashLoadout{
        .activeComboRules = { std::span<const EffectRule>(dashRules) },
        .stats = ChessCalculatedStats{ .speed = 50 },
    };
    const auto dashAbilities = chessAbilitiesForRoleStar(
        dashContent, *dashContent.role(700), 1, EffectDescriptionStyle::Compact, dashLoadout);
    REQUIRE(dashAbilities.size() == 2);
    CHECK(dashAbilities[0].form == Battle::BattleAttackForm::Melee);
    CHECK(dashAbilities[0].dashAttackSpeed.has_value());
    CHECK(dashAbilities[1].form == Battle::BattleAttackForm::Ranged);
    CHECK_FALSE(dashAbilities[1].dashAttackSpeed.has_value());
}
