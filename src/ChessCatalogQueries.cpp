#include "ChessCatalogQueries.h"

#include "BattleStarStats.h"
#include "BattlefieldData.h"
#include "ChessBattleMapCatalog.h"
#include "ChessBattleTerms.h"
#include "ChessEffectDescription.h"
#include "ChessRewardRules.h"
#include "battle/BattleEffectCommandSystem.h"
#include "battle/BattleInitialization.h"
#include "battle/BattleCombatIntent.h"
#include "battle/BattleRuntimeRules.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <map>
#include <ranges>
#include <utility>

namespace KysChess
{
const char* chessAttackFormLabel(Battle::BattleAttackForm form)
{
    using enum Battle::BattleAttackForm;
    switch (form)
    {
    case Fan: return "扇形";
    case Ring: return "環形";
    case Melee: return "近戰";
    case Chain: return "連鎖";
    case Ranged: return "遠程";
    }
    assert(false);
    return "";
}

const char* chessMagicTypeLabel(int magicType)
{
    switch (magicType)
    {
    case 0: return "醫療";
    case 1: return "拳掌";
    case 2: return "御劍";
    case 3: return "耍刀";
    default: return "奇門";
    }
}

int chessWeaponProficiency(const ChessCalculatedStats& stats, int magicType)
{
    switch (magicType)
    {
    case 0: return 0;
    case 1: return stats.fist;
    case 2: return stats.sword;
    case 3: return stats.knife;
    default: return stats.unusual;
    }
}

namespace
{

const EquipmentDef& requireEquipment(const ChessGameContent& content, int itemId)
{
    const auto found = std::ranges::find(content.equipment(), itemId, &EquipmentDef::itemId);
    assert(found != content.equipment().end());
    return *found;
}

bool alwaysAppliesOnCast(const EffectRule& rule, bool ultimate)
{
    return rule.event == EffectEvent::CastPlanned && rule.chancePct.value_or(100) == 100
        && rule.maxActivations == 0 && rule.everyNthEvent == 0
        && rule.sharedCooldownFrames == 0 && !rule.activationLimit
        && std::ranges::all_of(rule.conditions, [ultimate](const auto& condition) {
            const auto* slot = std::get_if<IsUltimateCondition>(&condition);
            return slot && slot->expected == ultimate;
        });
}

const ModifyCastAction* castRangeOverride(std::span<const EffectRule> rules, bool ultimate)
{
    for (const auto& rule : rules)
    {
        if (!alwaysAppliesOnCast(rule, ultimate)) continue;
        for (const auto& action : rule.actions)
        {
            const auto* cast = std::get_if<ModifyCastAction>(&action.value);
            if (cast && cast->rangeMode && cast->rangeMode != CastRangeMode::Preserve) return cast;
        }
    }
    return nullptr;
}

int castTravelPct(std::span<const EffectRule> rules, bool ultimate)
{
    int pct = 100;
    for (const auto& rule : rules)
    {
        if (!alwaysAppliesOnCast(rule, ultimate)) continue;
        for (const auto& action : rule.actions)
        {
            const auto* cast = std::get_if<ModifyCastAction>(&action.value);
            if (cast && cast->travelPct > 0) pct = pct * cast->travelPct / 100;
        }
    }
    return pct;
}

const ChessMagicEffectDefinition* ultimateEffects(const ChessGameContent& content, int magicId)
{
    const auto found = std::ranges::find(content.magicEffects(), magicId, &ChessMagicEffectDefinition::magicId);
    return found == content.magicEffects().end() ? nullptr : &*found;
}

Battle::BattleSkillDeliverySettings abilityDeliverySettings(const ChessMagicDefinition& magic,
    const ChessMagicEffectDefinition* effects, const ModifyCastAction* rangeOverride = nullptr)
{
    if (!rangeOverride && effects)
        rangeOverride = castRangeOverride(effects->rules, true);
    return Battle::battleSkillDeliverySettings(
        magic.AttackForm, magic.SelectDistance, magic.BattleProjectileSpeedPct, rangeOverride);
}

bool isCloseRangePoolForm(Battle::BattleAttackForm form)
{
    return form == Battle::BattleAttackForm::Melee || form == Battle::BattleAttackForm::Ring;
}

const ModifyAttackAction* replacingProjectileFan(std::span<const EffectRule> rules, bool ultimate)
{
    for (const auto& rule : rules)
    {
        if (!alwaysAppliesOnCast(rule, ultimate)) continue;
        for (const auto& action : rule.actions)
        {
            const auto* attack = std::get_if<ModifyAttackAction>(&action.value);
            if (attack && attack->pattern.kind == AttackPatternKind::Fan
                && !attack->addToBaseAttack && !attack->independentProjectile)
                return attack;
        }
    }
    return nullptr;
}

struct StaticLoadoutCastProfile
{
    int attackSpeedBonusPct{};
    int speedFlatBonus{};
    int speedPercentBonus{};
    bool statsIncludeLoadoutBonuses{};
    bool dashAttackEnabled{};
};

void accumulateStaticCastProfile(std::span<const EffectRule> rules, StaticLoadoutCastProfile& profile)
{
    for (const auto& rule : rules)
    {
        const bool unconditional = rule.conditions.empty()
            && rule.chancePct.value_or(100) == 100
            && rule.maxActivations == 0 && rule.everyNthEvent == 0
            && rule.sharedCooldownFrames == 0 && !rule.activationLimit;
        for (const auto& action : rule.actions)
        {
            if (const auto* modify = std::get_if<ModifyAttributeAction>(&action.value))
            {
                if (!unconditional || rule.event != EffectEvent::BattleInitialized
                    || rule.selector.excludeOwner
                    || (rule.selector.kind != EffectSelectorKind::Self
                        && rule.selector.kind != EffectSelectorKind::Allies))
                {
                    continue;
                }
                if (modify->amount.base != EffectNumberBase::Constant)
                {
                    continue;
                }
                if (modify->attribute == BattleAttribute::AttackSpeed
                    && modify->operation == AttributeOperation::PercentagePointAdd)
                {
                    profile.attackSpeedBonusPct += modify->amount.flat;
                }
                else if (modify->attribute == BattleAttribute::Speed)
                {
                    if (modify->operation == AttributeOperation::FlatAdd)
                    {
                        profile.speedFlatBonus += modify->amount.flat;
                    }
                    else if (modify->operation == AttributeOperation::PercentAdd)
                    {
                        profile.speedPercentBonus += modify->amount.flat;
                    }
                }
            }
            else if (const auto* cast = std::get_if<ModifyCastAction>(&action.value))
            {
                if (rule.event == EffectEvent::CastPlanned && cast->mobility == CastMobilityPolicy::DashAttack)
                {
                    profile.dashAttackEnabled = true;
                }
            }
        }
    }
}

StaticLoadoutCastProfile loadoutStaticCastProfile(
    const ChessGameContent& content, int roleId, const ChessAbilityLoadout& loadout)
{
    StaticLoadoutCastProfile profile;
    profile.statsIncludeLoadoutBonuses = loadout.statsIncludeLoadoutBonuses;
    for (const auto rules : loadout.activeComboRules)
        accumulateStaticCastProfile(rules, profile);
    for (const int itemId : loadout.equipmentItemIds)
    {
        if (itemId < 0) continue;
        const auto item = std::ranges::find(content.equipment(), itemId, &EquipmentDef::itemId);
        if (item != content.equipment().end())
            accumulateStaticCastProfile(item->rules, profile);
    }
    for (const auto& synergy : content.equipmentSynergies())
    {
        if (std::ranges::contains(loadout.equipmentItemIds, synergy.equipmentId)
            && std::ranges::contains(synergy.roleIds, roleId))
            accumulateStaticCastProfile(synergy.rules, profile);
    }
    if (loadout.neigongIds)
    {
        for (const int magicId : *loadout.neigongIds)
        {
            const auto found = std::ranges::find(content.neigong(), magicId, &NeigongDef::magicId);
            assert(found != content.neigong().end());
            accumulateStaticCastProfile(found->rules, profile);
        }
    }
    if (loadout.attackSpeedBonusPct)
        profile.attackSpeedBonusPct = *loadout.attackSpeedBonusPct;
    if (loadout.dashAttackEnabled)
        profile.dashAttackEnabled = *loadout.dashAttackEnabled;
    return profile;
}

const ModifyCastAction* loadoutRangeOverride(
    const ChessGameContent& content, int roleId, const ChessAbilityLoadout& loadout, bool ultimate)
{
    // Matches battle effect-source priority, previewing only unconditional range conversions.
    for (const auto rules : loadout.activeComboRules)
        if (const auto* cast = castRangeOverride(rules, ultimate)) return cast;
    for (const int itemId : loadout.equipmentItemIds)
    {
        if (itemId < 0) continue;
        const auto item = std::ranges::find(content.equipment(), itemId, &EquipmentDef::itemId);
        if (item != content.equipment().end())
            if (const auto* cast = castRangeOverride(item->rules, ultimate)) return cast;
    }
    for (const auto& synergy : content.equipmentSynergies())
    {
        if (std::ranges::contains(loadout.equipmentItemIds, synergy.equipmentId)
            && std::ranges::contains(synergy.roleIds, roleId))
            if (const auto* cast = castRangeOverride(synergy.rules, ultimate)) return cast;
    }
    if (loadout.neigongIds)
    {
        for (const int magicId : *loadout.neigongIds)
        {
            const auto found = std::ranges::find(content.neigong(), magicId, &NeigongDef::magicId);
            assert(found != content.neigong().end());
            if (const auto* cast = castRangeOverride(found->rules, ultimate)) return cast;
        }
    }
    return nullptr;
}

bool hasDescriptionRows(const RenderedEffectDescription& description)
{
    return !description.sections.empty();
}

std::string joinedRoleNames(
    const ChessGameContent& content,
    std::span<const int> roleIds)
{
    assert(!roleIds.empty());
    std::string result;
    for (std::size_t index = 0; index < roleIds.size(); ++index)
    {
        const auto* role = content.role(roleIds[index]);
        assert(role);
        if (index > 0) result += "、";
        result += role->Name;
    }
    return result;
}

struct AttackDeliveryText
{
    Battle::BattleAttackForm form{};
    std::string shape;
    ChessAnnotatedText geometry;
};

AttackDeliveryText describeAttackDelivery(const ChessMagicDefinition& magic,
    const Battle::BattleSkillDeliverySettings& settings, const Battle::BattleRuntimeRulesConfig& rules,
    const Battle::BattleAttackTagConfig& tags, bool ultimate, int travelPct, const ModifyAttackAction* projectileFan)
{
    using enum Battle::BattleAttackForm;
    const auto form = settings.form;
    AttackDeliveryText result{.form = form};
    const bool damagesHp = magic.HurtType == 0;
    result.geometry.text = damagesHp ? chessTermDefinition(ChessTerm::PhysicalDamage).label : "扣除內力";
    switch (form)
    {
    case Melee:
        result.shape = "melee";
        if (ultimate)
            result.geometry.text += std::format("，強化追擊。命中點{}像素內的敵人分攤一份傷害",
                tags.melee.splashRadius);
        else
            result.geometry.text += std::format("，每{}次出招強化追擊一次",
                tags.melee.strengthenedInterval);
        break;
    case Ranged:
    {
        const bool through = projectileFan ? projectileFan->through.value_or(true) : true;
        result.shape = through ? "piercing" : "projectile";
        if (projectileFan)
        {
            result.geometry.text += std::format("，向前展開{}度齊射", projectileFan->pattern.spreadDegrees);
            if (through) result.geometry.text += "，彈道可貫穿";
            break;
        }
        result.geometry.text += through ? "，直線貫穿" : "，單體直射";
        break;
    }
    case Chain:
    {
        const auto chain = Battle::battleChainDelivery(tags.chain, ultimate);
        result.shape = "conduction";
        result.geometry.text += std::format("，最多{}跳，威力每跳累減{}個百分點",
            chain.bounceCount, chain.damageReductionPerBouncePct);
        if (ultimate && tags.chain.ultimateOpeningStrengthPct != 100)
            result.geometry.text += std::format("，首擊威力{:+}%", tags.chain.ultimateOpeningStrengthPct - 100);
        result.geometry.text += std::format("。跳向{}像素內最近的未命中敵人", chain.bounceRange);
        break;
    }
    case Fan:
    case Ring:
    {
        const bool fan = form == Fan;
        const auto& cast = rules.castGeometry;
        const double speed = cast.projectileSpeed * settings.projectileSpeedPct / 100.0;
        const double extraTravel = Battle::battleAttackExtraTravelPixels(tags, form, ultimate);
        const double waveSpeed = Battle::battleAttackTravelSpeed(tags, form, ultimate, speed);
        const double radius = waveSpeed * Battle::projectileFramesForSelectDistance(cast, settings.selectDistance, speed, extraTravel, travelPct);
        result.shape = fan ? "fan_wave" : "ring_wave";
        const int edgeStrength = 100 - tags.travelDecayPct(form);
        result.geometry.text += std::format("，{}約{:.0f}像素", fan ? "向前掃" : "向外擴散", radius);
        if (edgeStrength < 100) result.geometry.text += std::format("，威力漸降至{}%", edgeStrength);
        if (!fan && ultimate && tags.ring.ultimateBonusPct > 0)
            result.geometry.text += std::format("，主擊威力+{}%", tags.ring.ultimateBonusPct);
        break;
    }
    }
    const auto followUp = tags.followUp(form, ultimate);
    if (!projectileFan && followUp.count > 0)
        result.geometry.text += std::format("。命中追加{}擊，每擊{}%威力", followUp.count, followUp.strengthPct);
    if (form == Melee && damagesHp && tags.melee.guardEnabled())
    {
        result.geometry.text += "。主擊扣血後獲";
        appendChessDuration(result.geometry, tags.melee.guardFrames);
        result.geometry.text += std::format("近戰護身，其他敵人造成的物理傷害降低{}%",
            tags.melee.guardReductionPct);
    }
    annotateChessGlossaryTerms(result.geometry);
    return result;
}

}  // namespace

std::string chessBattleMapDisplayName(const ChessGameContent& content, int mapId)
{
    if (const auto curated = ChessBattleMapCatalog::displayName(mapId); !curated.empty())
    {
        return std::string(curated);
    }
    const auto found = content.battleMaps().find(mapId);
    return found != content.battleMaps().end() && !found->second.name.empty()
        ? found->second.name
        : std::format("戰場 {}", mapId);
}

std::string chessItemDisplayName(const ChessGameContent& content, int itemId)
{
    if (itemId < 0)
    {
        return {};
    }
    const auto* item = content.item(itemId);
    assert(item);
    return item->name;
}

ChessCalculatedStats chessBaseRoleStats(const ChessRoleDefinition& role)
{
    return {
        role.MaxHP,
        role.MaxMP,
        role.Attack,
        role.Defence,
        role.Speed,
        role.Fist,
        role.Sword,
        role.Knife,
        role.Unusual,
        role.HiddenWeapon,
    };
}

ChessCalculatedStats chessRoleStats(
    const ChessRoleDefinition& role,
    const ChessGameContent& content,
    int star,
    int fightsWon,
    int amplifiedGrowthPercent,
    const FightWinGrowthRule& extraGrowth,
    std::optional<int> tier)
{
    const auto& balance = content.balance();
    const auto base = content.roleCombatBase(role, tier.value_or(role.Cost));
    const auto stats = computeStarBoostedStats(
        {
            base.hp,
            base.attack,
            base.defence,
            base.speed,
            role.Fist,
            role.Sword,
            role.Knife,
            role.Unusual,
            role.HiddenWeapon,
        },
        {
            balance.starHPMult,
            balance.starAtkMult,
            balance.starDefMult,
            balance.starMartialMult,
            balance.starSpdMult,
            balance.starFlatHP,
            balance.starFlatAtk,
            balance.starFlatDef,
            balance.fightWinGrowthHP,
            balance.fightWinGrowthAtk,
            balance.fightWinGrowthDef,
            balance.fightWinGrowthWeapon,
            balance.fightWinGrowthSpeed,
        },
        star,
        fightsWon, extraGrowth.maxHp, extraGrowth.attack, extraGrowth.defence, amplifiedGrowthPercent);
    return {
        stats.hp,
        role.MaxMP,
        stats.atk,
        stats.def,
        stats.spd,
        stats.fist,
        stats.sword,
        stats.knife,
        stats.unusual,
        stats.hidden,
    };
}

ChessCalculatedStats chessPieceStats(
    const ChessGameContent& content,
    const ChessSessionPiece& piece,
    std::optional<int> tier)
{
    const auto* role = content.role(piece.roleId);
    assert(role);
    return chessRoleStats(*role, content, piece.star, piece.fightsWon, 0, {}, tier);
}

ChessPieceStatBreakdown chessPieceStatBreakdown(
    const ChessGameContent& content,
    const ChessSessionState& state,
    const ChessSessionPiece& piece)
{
    FightWinGrowthRule extraGrowth;
    if (piece.deployed)
    {
        const auto progresses = evaluateChessComboProgresses(state, content);
        for (std::size_t i = 0; i < progresses.size(); ++i)
        {
            const auto& progress = progresses[i];
            if (!progress.active || !std::ranges::any_of(progress.contributions, [&](const auto& contribution) {
                    return std::ranges::contains(contribution.unitIds, piece.instanceId);
                })) continue;
            // Matches battle initialization: use only the active threshold, including equipment-granted combo contributors.
            const auto growth = sumFightWinGrowth(content.combos()[i].thresholds[progress.activeThresholdIndex].managementRules);
            extraGrowth.maxHp += growth.maxHp;
            extraGrowth.attack += growth.attack;
            extraGrowth.defence += growth.defence;
        }
    }
    const auto* role = content.role(piece.roleId);
    assert(role);
    const int tier = content.effectiveTier(piece.roleId, state.backboneConvertedRoleId);
    const auto total = chessRoleStats(*role, content, piece.star, piece.fightsWon, 0, extraGrowth, tier);
    const auto withoutWins = chessRoleStats(*role, content, piece.star, 0, 0, extraGrowth, tier);
    return {total, chessStatDelta(total, withoutWins)};
}

ChessCalculatedStats chessPreparedUnitBaselineStats(
    const ChessGameContent& content,
    const PreparedChessBattleUnit& unit)
{
    const auto* role = content.role(unit.roleId);
    assert(role);
    return chessRoleStats(*role, content, unit.star, unit.fightsWon, unit.amplifiedGrowthPercent, {}, unit.tier);
}

ChessCalculatedStats chessInitializedCombatStats(
    const Battle::BattleInitializationRoleDelta& initialized)
{
    return {
        initialized.vitals.maxHp,
        initialized.vitals.maxMp,
        initialized.stats.attack,
        initialized.stats.defence,
        initialized.stats.speed,
        initialized.fist,
        initialized.sword,
        initialized.knife,
        initialized.unusual,
        initialized.hiddenWeapon,
    };
}

ChessCalculatedStats chessStatDelta(
    const ChessCalculatedStats& initialized,
    const ChessCalculatedStats& baseline)
{
    return {
        initialized.maxHp - baseline.maxHp,
        initialized.maxMp - baseline.maxMp,
        initialized.attack - baseline.attack,
        initialized.defence - baseline.defence,
        initialized.speed - baseline.speed,
        initialized.fist - baseline.fist,
        initialized.sword - baseline.sword,
        initialized.knife - baseline.knife,
        initialized.unusual - baseline.unusual,
        initialized.hiddenWeapon - baseline.hiddenWeapon,
    };
}

namespace
{
ChessAbilityMetadata abilityMetadata(
    const ChessGameContent& content,
    const ChessMagicDefinition& magic,
    std::vector<ChessAbilityStarPower> powerByStar,
    EffectDescriptionStyle descriptionStyle, bool ultimate, const ModifyCastAction* rangeOverride,
    std::optional<ChessCalculatedStats> stats = std::nullopt,
    StaticLoadoutCastProfile castProfile = {})
{
    RenderedEffectDescription effects;
    const ModifyAttackAction* projectileFan{};
    const auto* definition = ultimate ? ultimateEffects(content, magic.ID) : nullptr;
    if (definition)
    {
        effects = describeGameplayEffects(definition->effects, descriptionStyle);
        projectileFan = replacingProjectileFan(definition->rules, ultimate);
        accumulateStaticCastProfile(definition->rules, castProfile);
    }
    const auto settings = abilityDeliverySettings(magic, definition, rangeOverride);
    const bool hasConfiguredEffects = hasDescriptionRows(effects);
    const auto& tags = content.attackTags();
    const auto rules = Battle::makeHadesBattleRuntimeRules(BattlefieldData::TileWidth, BattlefieldData::CoordinateCount, tags);
    const int travelPct = definition ? castTravelPct(definition->rules, ultimate) : 100;
    auto delivery = describeAttackDelivery(magic, settings, rules, tags, ultimate, travelPct, projectileFan);
    const auto operation = Battle::battleSkillOperation(delivery.form);
    const int effectiveSpeed = !stats ? 0
        : castProfile.statsIncludeLoadoutBonuses ? stats->speed
        : Battle::BattleEffectCommandSystem::antiComboAttributeValue({
              .baseValue = stats->speed,
              .flatTotal = castProfile.speedFlatBonus,
              .percentTotal = castProfile.speedPercentBonus,
          });
    const int proficiency = stats ? chessWeaponProficiency(*stats, magic.MagicType) : 0;
    const int intervalFrames = Battle::battleActionCooldownFrames(
        rules.castConfig, operation, effectiveSpeed, proficiency, castProfile.attackSpeedBonusPct);
    const double attackSpeed = Battle::battleEffectiveAttackSpeed(
        rules.castConfig, operation, effectiveSpeed, proficiency, castProfile.attackSpeedBonusPct);
    std::optional<double> dashAttackSpeed;
    if (castProfile.dashAttackEnabled && delivery.form == Battle::BattleAttackForm::Melee)
    {
        dashAttackSpeed = Battle::battleEffectiveAttackSpeed(
            rules.castConfig, Battle::BattleOperationType::Dash, 0, 0, castProfile.attackSpeedBonusPct);
    }
    return {
        magic.ID,
        magic.Name,
        std::move(powerByStar),
        std::move(delivery.shape),
        settings.selectDistance,
        std::move(delivery.geometry),
        std::move(effects),
        ultimate && !hasConfiguredEffects ? "沒有額外配置的特殊效果" : std::string{},
        delivery.form,
        Battle::battleAttackReach(delivery.form, settings.selectDistance,
            rules.movementConfig, rules.castGeometry, tags, rules.meleeAttackHitRadius),
        ultimate,
        magic.MagicType,
        intervalFrames,
        attackSpeed,
        effectiveSpeed,
        castProfile.attackSpeedBonusPct,
        dashAttackSpeed,
    };
}
}  // namespace

ChessAbilityMetadata chessAbilityMetadata(
    const ChessGameContent& content,
    const ChessMagicDefinition& magic,
    std::vector<ChessAbilityStarPower> powerByStar,
    EffectDescriptionStyle descriptionStyle, bool ultimate)
{
    return abilityMetadata(content, magic, std::move(powerByStar), descriptionStyle, ultimate, nullptr);
}

bool validateChessPoolAttackForms(const ChessGameContent& content, const ChessDiagnosticSink& diagnostics)
{
    bool valid = true;
    for (const int roleId : content.poolRoleIds())
    {
        const auto* role = content.role(roleId);
        if (!role)
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "棋池武學",
                std::format("找不到棋池角色 {}", roleId));
            valid = false;
            continue;
        }
        for (int star = 1; star <= ROLE_MAGIC_COUNT / SLOTS_PER_STAR; ++star)
        {
            const auto skills = chessRoleMagicsForStar(content, *role, star);
            if (skills.empty()) continue;
            const auto& normal = *skills.front().first;
            const auto& ultimate = *skills.back().first;
            const auto normalForm = normal.AttackForm;
            if (isCloseRangePoolForm(normalForm)) continue;
            const auto delivery = abilityDeliverySettings(ultimate, ultimateEffects(content, ultimate.ID));
            const auto ultimateForm = delivery.form;
            if (!isCloseRangePoolForm(ultimateForm)) continue;
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "棋池武學",
                std::format("{}（{}星）的普攻「{}」為{}，絕招「{}」為{}。遠距普攻須搭配遠程、扇形或連鎖絕招",
                    role->Name, star, normal.Name, chessAttackFormLabel(normalForm),
                    ultimate.Name, chessAttackFormLabel(ultimateForm)));
            valid = false;
        }
    }
    return valid;
}

std::vector<ChessAbilityMetadata> chessAbilitiesForRoleStar(
    const ChessGameContent& content,
    const ChessRoleDefinition& role,
    int star,
    EffectDescriptionStyle descriptionStyle,
    const ChessAbilityLoadout& loadout,
    std::optional<int> tier)
{
    std::vector<ChessAbilityMetadata> result;
    const int resolvedTier = tier.value_or(role.Cost);
    const auto slots = content.roleCastSlots(role, star, resolvedTier);
    if (!slots) return result;
    const auto stats = loadout.stats.value_or(chessRoleStats(role, content, star, 0, 0, {}, resolvedTier));
    const auto castProfile = loadoutStaticCastProfile(content, role.ID, loadout);
    for (const bool ultimate : {false, true})
    {
        const auto& [magic, power] = ultimate ? slots->ultimate : slots->normal;
        result.push_back(abilityMetadata(content, *magic, {{star, power}}, descriptionStyle, ultimate,
            loadoutRangeOverride(content, role.ID, loadout, ultimate), stats, castProfile));
    }
    return result;
}

ChessRoleMetadata chessRoleMetadata(
    const ChessGameContent& content,
    int roleId,
    EffectDescriptionStyle descriptionStyle)
{
    const auto* role = content.role(roleId);
    assert(role);
    ChessRoleMetadata result;
    result.roleId = roleId;
    result.name = role->Name;
    result.cost = role->Cost;
    result.baseStats = chessBaseRoleStats(*role);
    std::map<std::pair<int, bool>, std::size_t> abilityIndexes;
    for (int star = 1; star <= ROLE_MAGIC_COUNT / SLOTS_PER_STAR; ++star)
    {
        for (auto& ability : chessAbilitiesForRoleStar(content, *role, star, descriptionStyle))
        {
            const auto [index, inserted] = abilityIndexes.try_emplace(
                std::pair{ability.magicId, ability.ultimate}, result.abilities.size());
            if (inserted)
                result.abilities.push_back(std::move(ability));
            else
                result.abilities[index->second].powerByStar.push_back(ability.powerByStar.front());
        }
    }
    for (const auto& combo : content.combos())
    {
        if (std::ranges::contains(combo.memberRoleIds, roleId))
        {
            result.combos.push_back(combo.name);
        }
    }
    return result;
}

ChessEquipmentMetadata chessEquipmentMetadata(
    const ChessGameContent& content,
    int itemId,
    EffectDescriptionStyle descriptionStyle)
{
    const auto& definition = requireEquipment(content, itemId);
    const auto* item = content.item(itemId);
    assert(item);
    ChessEquipmentMetadata result;
    result.itemId = itemId;
    result.name = item->name;
    result.tier = definition.tier;
    result.equipType = definition.equipType;
    const auto& equipmentDocument = definition.effects;
    result.specialEffects = describeGameplayEffects(equipmentDocument, descriptionStyle);
    result.countsAsCombos = countsAsComboNames(definition.managementRules);
    if (!result.countsAsCombos.empty())
    {
        result.comboCountingNote = "讓裝備者視為該羈絆的一名成員；同一角色在同一羈絆只計一次，裝在原成員身上不會額外加點";
    }
    for (const auto& synergy : content.equipmentSynergies())
    {
        if (synergy.equipmentId != itemId)
        {
            continue;
        }
        ChessEquipmentCharacterBonusMetadata bonus;
        bonus.roleIds = synergy.roleIds;
        for (const int roleId : synergy.roleIds)
        {
            const auto* role = content.role(roleId);
            assert(role);
            bonus.roles.push_back(role->Name);
        }
        bonus.countsAsCombos = countsAsComboNames(synergy.managementRules);
        const auto& synergyDocument = synergy.effects;
        bonus.effects = describeGameplayEffects(synergyDocument, descriptionStyle);
        result.characterBonuses.push_back(std::move(bonus));
    }
    return result;
}

ChessComboMetadata chessComboMetadata(
    const ChessGameContent& content,
    const ComboDef& definition,
    int physicalCount,
    int effectiveCount,
    int activeThresholdIndex,
    int nextThresholdIndex,
    const std::vector<ResolvedChessComboContribution>& contributions,
    EffectDescriptionStyle descriptionStyle,
    std::span<const int> requiredCounts)
{
    ChessComboMetadata result;
    result.comboId = definition.id;
    result.name = definition.name;
    result.physicalCount = physicalCount;
    result.effectiveCount = effectiveCount;
    result.activeThresholdIndex = activeThresholdIndex;
    result.nextThresholdIndex = nextThresholdIndex;
    result.active = activeThresholdIndex >= 0;
    ChessComboProgress progress;
    progress.physicalCount = physicalCount;
    progress.effectiveCount = effectiveCount;
    progress.activeThresholdIndex = activeThresholdIndex;
    progress.nextThresholdIndex = nextThresholdIndex;
    progress.active = result.active;
    progress.isAntiCombo = definition.isAntiCombo;
    progress.starSynergyBonus = definition.starSynergyBonus;
    const auto requiredCount = [&](int index) {
        return requiredCounts.empty() ? definition.thresholds[index].count : requiredCounts[index];
    };
    if (!definition.thresholds.empty())
    {
        progress.displayTargetCount = definition.isAntiCombo
            ? requiredCount(0)
            : nextThresholdIndex >= 0
                ? requiredCount(nextThresholdIndex)
                : requiredCount(static_cast<int>(definition.thresholds.size()) - 1);
    }
    result.progressCount = formatChessComboProgressCount(progress);
    result.countExplanation = "physical_count 是不重複角色數；effective_count 再加上此羈絆允許的星級及天賦加點；裝備只讓非成員取得成員資格，不會讓同一角色重複計點";
    for (const int roleId : definition.memberRoleIds)
    {
        const auto* role = content.role(roleId);
        assert(role);
        result.members.push_back(role->Name);
    }
    for (int index = 0; index < static_cast<int>(definition.thresholds.size()); ++index)
    {
        const auto& threshold = definition.thresholds[index];
        ChessComboThresholdMetadata metadata;
        metadata.requiredCount = requiredCount(index);
        metadata.name = threshold.name;
        metadata.active = index <= activeThresholdIndex;
        metadata.effects = describeGameplayEffectsAndManagementRules(
            threshold.effects,
            threshold.managementRules,
            descriptionStyle);
        result.thresholds.push_back(std::move(metadata));
    }
    for (const auto& contribution : contributions)
    {
        const auto* role = content.role(contribution.roleId);
        assert(role);
        ChessComboContributionMetadata metadata;
        metadata.roleId = contribution.roleId;
        metadata.roleName = role->Name;
        metadata.unitIds = contribution.unitIds;
        metadata.countedStar = contribution.countedStar;
        metadata.physicalPoints = contribution.physicalPoints;
        metadata.starBonusPoints = contribution.starBonusPoints;
        metadata.effectivePoints = contribution.physicalPoints + contribution.starBonusPoints;
        metadata.naturalMember = contribution.naturalMember;
        for (const int equipmentItemId : contribution.equipmentItemIds)
        {
            metadata.equipmentSources.push_back({
                equipmentItemId,
                chessItemDisplayName(content, equipmentItemId),
            });
        }
        if (contribution.naturalMember && !contribution.equipmentItemIds.empty())
        {
            metadata.explanation = "角色本身已屬於羈絆；裝備亦可計作此羈絆，但不重複加點";
        }
        else if (!contribution.equipmentItemIds.empty())
        {
            metadata.explanation = "角色由裝備取得此羈絆的成員資格";
        }
        else
        {
            metadata.explanation = "角色本身屬於此羈絆";
        }
        if (contribution.starBonusPoints > 0)
        {
            metadata.explanation += std::format(
                "；{}★另提供 {} 點星級加成",
                contribution.countedStar,
                contribution.starBonusPoints);
        }
        result.contributions.push_back(std::move(metadata));
    }
    return result;
}

ChessChallengeMetadata chessChallengeMetadata(
    const ChessGameContent& content,
    const BalanceConfig::ChallengeDef& challenge)
{
    ChessChallengeMetadata result;
    result.name = challenge.name;
    result.description = challenge.description;
    const int equippedWeapons = static_cast<int>(std::ranges::count_if(
        challenge.enemies,
        [](const auto& enemy) { return enemy.weaponId >= 0; }));
    const int equippedArmor = static_cast<int>(std::ranges::count_if(
        challenge.enemies,
        [](const auto& enemy) { return enemy.armorId >= 0; }));
    std::string starSummary = "無敵人";
    if (!challenge.enemies.empty())
    {
        const auto [minimumStar, maximumStar] = std::ranges::minmax_element(
            challenge.enemies,
            {},
            &BalanceConfig::ChallengeEnemy::star);
        starSummary = minimumStar->star == maximumStar->star
            ? std::format("全 {}★", minimumStar->star)
            : std::format("{}★至 {}★", minimumStar->star, maximumStar->star);
    }
    result.summaryDescription = std::format(
        "{}；{} 名敵人；{}；武器 {}/{}、防具 {}/{}；獎勵擇一：",
        challenge.description,
        challenge.enemies.size(),
        starSummary,
        equippedWeapons,
        challenge.enemies.size(),
        equippedArmor,
        challenge.enemies.size());
    for (const auto& enemy : challenge.enemies)
    {
        const auto* role = content.role(enemy.roleId);
        assert(role);
        ChessChallengeEnemyMetadata metadata;
        metadata.roleId = enemy.roleId;
        metadata.name = role->Name;
        metadata.star = enemy.star;
        if (enemy.weaponId >= 0)
        {
            metadata.weapon = chessEquipmentMetadata(content, enemy.weaponId);
        }
        if (enemy.armorId >= 0)
        {
            metadata.armor = chessEquipmentMetadata(content, enemy.armorId);
        }
        result.enemies.push_back(std::move(metadata));
    }
    for (std::size_t index = 0; index < challenge.rewards.size(); ++index)
    {
        auto description = chessChallengeRewardDescription(content, challenge.rewards[index]);
        result.rewards.push_back(description);
        if (index > 0)
        {
            result.summaryDescription += "、";
        }
        result.summaryDescription += description;
    }
    return result;
}

const char* chessEffectCatalogSourceLabel(ChessEffectCatalogSource source)
{
    switch (source)
    {
    case ChessEffectCatalogSource::Magic: return "絕招";
    case ChessEffectCatalogSource::Equipment: return "裝備";
    case ChessEffectCatalogSource::EquipmentSynergy: return "專屬";
    case ChessEffectCatalogSource::Neigong: return "內功";
    case ChessEffectCatalogSource::ComboThreshold: return "羈絆";
    }
    std::unreachable();
}

std::vector<ChessEffectCatalogEntry> chessEffectCatalog(
    const ChessGameContent& content,
    EffectDescriptionStyle descriptionStyle)
{
    std::vector<ChessEffectCatalogEntry> result;
    const auto appendRules = [&result, descriptionStyle](
        ChessEffectCatalogSource source,
        int sourceId,
        const std::string& sourceName,
        const std::string& sourceContext,
        std::span<const GameplayEffect> definitions,
        std::span<const ChessNonBattleRule> managementRules = {})
    {
        for (std::size_t index = 0; index < definitions.size(); ++index)
        {
            const auto document = std::span<const GameplayEffect>{&definitions[index], 1};
            result.push_back({
                .source = source,
                .sourceId = sourceId,
                .sourceName = sourceName,
                .sourceContext = sourceContext,
                .ruleOrdinal = index + 1,
                .sourceRuleCount = definitions.size() + managementRules.size(),
                .effects = describeGameplayEffects(document, descriptionStyle),
            });
        }
        for (std::size_t index = 0; index < managementRules.size(); ++index)
        {
            RenderedEffectDescription effects;
            appendStandaloneDescriptionRow(effects,
                chessNonBattleRuleDescription(managementRules[index]));
            result.push_back({
                .source = source,
                .sourceId = sourceId,
                .sourceName = sourceName,
                .sourceContext = sourceContext,
                .ruleOrdinal = definitions.size() + index + 1,
                .sourceRuleCount = definitions.size() + managementRules.size(),
                .effects = std::move(effects),
            });
        }
    };

    for (const auto& definition : content.magicEffects())
    {
        appendRules(
            ChessEffectCatalogSource::Magic,
            definition.magicId,
            definition.name,
            std::format("武功 ID {}", definition.magicId),
            definition.effects);
    }

    for (const auto& definition : content.equipment())
    {
        appendRules(
            ChessEffectCatalogSource::Equipment,
            definition.itemId,
            chessItemDisplayName(content, definition.itemId),
            std::format("{} · {} · 裝備 ID {}",
                chessRewardTierLabel(definition.tier),
                chessEquipmentTypeName(definition.equipType),
                definition.itemId),
            definition.effects,
            definition.managementRules);
    }

    for (const auto& synergy : content.equipmentSynergies())
    {
        const auto& equipment = requireEquipment(content, synergy.equipmentId);
        const auto roles = joinedRoleNames(content, synergy.roleIds);
        appendRules(
            ChessEffectCatalogSource::EquipmentSynergy,
            synergy.equipmentId,
            // Use only the equipment name as the catalog title; member roles grow with config and are shown via sourceContext
            // so the overview menu column width does not blow up with role count.
            chessItemDisplayName(content, synergy.equipmentId),
            std::format("{}專屬 · {} · {} · 裝備 ID {}",
                roles,
                chessRewardTierLabel(equipment.tier),
                chessEquipmentTypeName(equipment.equipType),
                synergy.equipmentId),
            synergy.effects,
            synergy.managementRules);
    }

    for (const auto& definition : content.neigong())
    {
        appendRules(
            ChessEffectCatalogSource::Neigong,
            definition.magicId,
            definition.name,
            std::format("{} · 武功 ID {}",
                chessRewardTierLabel(definition.tier),
                definition.magicId),
            definition.effects);
    }

    for (const auto& combo : content.combos())
    {
        if (combo.isNpcOnly) continue;
        for (const auto& threshold : combo.thresholds)
        {
            appendRules(
                ChessEffectCatalogSource::ComboThreshold,
                combo.id,
                std::format("{} · {}", combo.name, threshold.name),
                std::format("{}人門檻 · 羈絆 ID {}", threshold.count, combo.id),
                threshold.effects,
                threshold.managementRules);
        }
    }
    return result;
}

}  // namespace KysChess
