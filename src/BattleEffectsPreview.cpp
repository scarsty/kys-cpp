#include "BattleEffectsPreview.h"
#include "BattleVfxRenderer.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneRenderMath.h"
#include "battle/BattleDamageSystem.h"
#include "Button.h"
#include "ChessApplicationSessionHost.h"
#include "ChessCatalogQueries.h"
#include "ChessGameContent.h"
#include "ChessUiStyle.h"
#include "ScenePreloader.h"
#include "strfunc.h"

#include <array>
#include <format>
#include <set>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{
constexpr std::array StatusNames{"中毒", "流血", "眩暈", "封內", "寒毒", "枯骨", "七星", "化勁",
    "刺目", "無影落空", "傷害抵擋", "單次承傷上限", "戰意", "真氣", "毒爆蓄積", "無影",
    "劍意護身", "下次暴擊（內部提示）", "狂暴", "化功", "護盾與破裂", "治療", "回內", "淨化",
    "格擋（基準）", "治療＋增益", "治療＋中毒", "治療＋回內", "劍意觸發", "護體觸發", "火勁觸發", "淨化＋治療"};

std::vector<float> explicitFlankAngles(const ChessGameContent& content, int magicId)
{
    std::vector<float> angles;
    for (const auto& definition : content.magicEffects())
    {
        if (definition.magicId != magicId) continue;
        for (const auto& rule : definition.rules)
            for (const auto& action : rule.actions)
                if (const auto* attack = std::get_if<ModifyAttackAction>(&action.value);
                    attack && attack->pattern.kind == AttackPatternKind::Flanks)
                {
                    const int count = attack->pattern.projectileCount;
                    const int pairs = (count + 1) / 2;
                    for (int i = 0; i < count; ++i)
                        angles.push_back(float(attack->pattern.spreadDegrees * (i / 2 + 1))
                            / (pairs * 2) * (i % 2 == 0 ? -1 : 1) * float(M_PI) / 180);
                }
    }
    return angles;
}

void dummy(Pointf foot)
{
    BattleVfxGeometry shape;
    using namespace BattleVfxShapes;
    const BattlePresentationColor body{129, 143, 156, 210};
    arc(shape, {0, -86}, 8, 9, 0, 6.283185f, body, 2);
    line(shape, {0, -76}, {0, -32}, body, 14);
    line(shape, {-2, -65}, {-22, -48}, body, 5);
    line(shape, {2, -65}, {22, -56}, body, 5);
    line(shape, {-3, -34}, {-14, 0}, body, 5);
    line(shape, {3, -34}, {14, 0}, body, 5);
    drawBattleVfx(shape, foot);
}

void previewFlight(const BattleVfxProfile& profile, int age, Pointf muzzle, Pointf direction, float distance,
    BattleAttackForm style = BattleAttackForm::Ranged, int duration = 120)
{
    BattleAttackEffect projectile;
    projectile.Frame = age;
    projectile.TotalFrame = duration;
    projectile.HasLaunchPose = true;
    projectile.RenderDirection = direction;
    projectile.VisualEffectId = profile.flightEftId;
    projectile.WugongVfx = profile;
    projectile.Pos = direction * distance;
    projectile.AttackForm = style;
    projectile.TravelTarget = direction * 152;
    const auto screen = [&](Pointf p) { return muzzle + Pointf{p.x, p.y * .5f - p.z + BattleQiHeight}; };
    if (isBattleWave(style))
    {
        drawBattleWave(projectile, screen);
        return;
    }
    drawBattleAttackEffect(projectile, projectile.Pos, [&](Pointf p, Pointf heading) -> std::optional<BattleVfxProjection> {
        return BattleVfxProjection{screen(p), std::atan2(heading.y * .5f, heading.x), 1};
    });
}
}

BattleEffectsPreview::BattleEffectsPreview(const ChessGameContent& content, int initialSkillId) : content_(content)
{
    setBackgroundPolicy(UiBackground::None);
    for (const auto& [id, magic] : content.magics())
        if (id >= 0 && !magic.Name.empty()) skills_.push_back(id);
    const bool focused = initialSkillId >= 0 && content.magic(initialSkillId);
    if (focused) skills_ = {initialSkillId};
    for (int id : content.poolRoleIds())
    {
        const auto& role = *content.role(id);
        const auto previousCount = casts_.size();
        std::set<std::pair<int, bool>> seen;
        for (int star = 1; star <= ROLE_MAGIC_COUNT / SLOTS_PER_STAR; ++star)
        {
            for (const auto& ability : chessAbilitiesForRoleStar(content, role, star, EffectDescriptionStyle::Compact))
            {
                if (focused && ability.magicId != initialSkillId) continue;
                const bool melee = ability.baseOperation == BattleOperationType::Melee;
                if (seen.emplace(ability.magicId, melee).second)
                    casts_.push_back({id, ability.magicId, melee});
            }
        }
        if (casts_.size() == previousCount) continue;
        const auto path = std::format("fight/fight{:03}", role.HeadID);
        const auto text = TextureManager::getInstance()->getTextureGroup(path)->getFileContent("fightframe.txt");
        std::vector<int> values;
        strfunc::findNumbers(text, &values);
        auto& frames = fight_frames_[role.HeadID];
        for (size_t i = 0; i + 1 < values.size(); i += 2) frames[values[i]] = values[i + 1];
    }
    lighting_.reset(64, 32, std::vector<std::uint8_t>(65 * 65));
    const auto button = [&](const char* text, int x, UiAction action)
    {
        auto* b = addChild<Button>();
        b->setText(text).setFlatStyle(160, 48).setPosition(x, 644);
        onClick(*b, std::move(action));
    };
    button("上一頁", 44, [this] { page_ = (page_ + pageCount() - 1) % pageCount(); reset(); });
    button("下一頁", 216, [this] { page_ = (page_ + 1) % pageCount(); reset(); });
    button("武功／狀態", 388, [this] { statusMode_ = !statusMode_; page_ = 0; reset(); });
    button("暫停／播放", 560, [this] { paused_ = !paused_; });
    button("逐幀", 732, [this] { paused_ = true; step(); });
    button("重新播放", 904, [this] { reset(); });
    button("返回", 1076, resultAction(0));
    constexpr std::array labels{"近戰短擊", "近戰絕招", "遠程單發", "連擊／招式側翼", "10 對 10"};
    constexpr std::array positions{276, 388, 500, 612, 788};
    constexpr std::array widths{104, 104, 104, 168, 96};
    for (size_t i = 0; i < mode_buttons_.size(); ++i)
    {
        auto* mode = mode_buttons_[i] = addChild<Button>();
        mode->setText(labels[i]).setFontSize(18).setFlatStyle(widths[i], 36).setPosition(positions[i], 16);
        onClick(*mode, [this, i] { setMode(static_cast<Mode>(i)); });
    }
    setMode(focused ? Mode::Single : Mode::Crowd);
    auto* speed = addChild<Button>();
    speed->setText("速度 1×").setFlatStyle(104, 36).setPosition(896, 16);
    onClick(*speed, [this, speed] {
        speedIndex_ = (speedIndex_ + 1) % 3;
        constexpr std::array labels{"速度 0.5×", "速度 1×", "速度 2×"};
        speed->setText(labels[speedIndex_]);
    });
    onBack(resultAction(0));
    reset();
}

void BattleEffectsPreview::setMode(Mode mode)
{
    mode_ = mode;
    page_ = page_ % pageCount();
    statusMode_ = false;
    for (size_t i = 0; i < mode_buttons_.size(); ++i) mode_buttons_[i]->setFlatPrimary(i == static_cast<size_t>(mode));
    // 暫停切換時對齊有出手動作的幀，不跳回看不到特效的第零幀。
    if (paused_)
    {
        frame_ = 20;
        statuses_.clear();
        advance();
    }
}

void BattleEffectsPreview::reset()
{
    frame_ = 0;
    statuses_.clear();
    advance();
}

int BattleEffectsPreview::pageCount() const
{
    if (!statusMode_ && mode_ == Mode::Crowd) return std::max(1, (static_cast<int>(casts_.size()) + 19) / 20);
    return statusMode_ ? (static_cast<int>(StatusNames.size()) + 7) / 8 : (static_cast<int>(skills_.size()) + 7) / 8;
}

void BattleEffectsPreview::advance()
{
    std::array<BattleStatusVfxUnit, 8> units;
    std::vector<BattleLogEvent> logs;
    std::vector<BattleVisualEvent> visuals;
    for (int i = 0; i < 8; ++i)
    {
        auto& unit = units[i];
        unit.unitId = i;
        const int index = (statusMode_ ? page_ : 0) * 8 + i;
        if (frame_ >= 12 && frame_ < 78)
        {
            if (index < 20) unit.marks[index] = index < 2 ? 3 : 1;
            if (index == 20) { unit.shield = 100; unit.statusShield = 20; unit.staggerShield = 30; }
            if ((index == 23 && frame_ < 36) || index == 26)
                unit.marks[static_cast<size_t>(BattleStatusKind::Poison)] = 3;
        }
        if ((frame_ == 36 || frame_ == 54) && index < 2)
        {
            BattleLogEvent tick;
            tick.type = BattleLogEventType::Damage;
            tick.targetUnitId = i;
            tick.amount = 20;
            tick.damageKind = index == 0 ? BattleDamageKind::Poison : BattleDamageKind::Bleed;
            logs.push_back(tick);
        }
        if (frame_ == 36 && (index == 21 || index == 23))
        {
            BattleLogEvent heal;
            heal.targetUnitId = i;
            heal.type = BattleLogEventType::Heal;
            heal.amount = 80;
            logs.push_back(heal);
            if (index == 23) { heal.type = BattleLogEventType::Status; heal.statusId = BattleStatusSemanticId::StatusRemoved; logs.push_back(heal); }
        }
        if (frame_ == 36 && index == 22)
        {
            BattleLogEvent mana;
            mana.targetUnitId = i;
            mana.statusId = BattleStatusSemanticId::ResourceChanged;
            mana.resourceId = BattleResourceSemanticId::MagicPoints;
            mana.newAmount = 40;
            logs.push_back(mana);
        }
        if (frame_ == 36 && index >= 25)
        {
            const auto roleCue = [&](int id) {
                BattleVisualEvent cue;
                cue.type = BattleVisualEventType::RoleEffect;
                cue.targetUnitId = i;
                cue.effectId = id;
                visuals.push_back(cue);
            };
            if (index <= 27 || index == 31) roleCue(EFT_HEAL);
            if (index == 25) roleCue(EFT_CUE_POSITIVE);
            if (index == 26)
            {
                BattleLogEvent tick;
                tick.type = BattleLogEventType::Damage;
                tick.targetUnitId = i;
                tick.amount = 20;
                tick.damageKind = BattleDamageKind::Poison;
                logs.push_back(tick);
            }
            if (index == 27)
            {
                BattleLogEvent mana;
                mana.type = BattleLogEventType::Heal;
                mana.targetUnitId = i;
                mana.amount = 40;
                mana.resourceId = BattleResourceSemanticId::MagicPoints;
                logs.push_back(mana);
            }
            if (index == 28) roleCue(EFT_CUE_SWORD);
            if (index == 29) roleCue(EFT_CUE_GUARDIAN);
            if (index == 30) roleCue(EFT_CUE_FIRE);
            if (index == 31) roleCue(EFT_CUE_CLEANSE);
        }
    }
    statuses_.synchronize(frame_, units, logs, visuals);
}

UiTask<void> BattleEffectsPreview::playback(UiFlow& ui)
{
    for (;;)
    {
        co_await ui.nextFrame();
        if (paused_) continue;
        ++playbackTick_;
        const int count = speedIndex_ == 2 ? 2 : speedIndex_ == 0 ? playbackTick_ % 2 : 1;
        for (int i = 0; i < count; ++i) step();
    }
}

void BattleEffectsPreview::step()
{
    if (++frame_ >= 120)
    {
        if (!statusMode_ && mode_ == Mode::Crowd) page_ = (page_ + 1) % pageCount();
        reset();
    }
    else advance();
}

void BattleEffectsPreview::drawProjectile(const ChessMagicDefinition& magic, int x, int y)
{
    const int effectId = magic.BattleVisualEffectID;
    const auto resolved = battleWugongVfxProfile(effectId);
    assert(resolved);
    const auto& profile = *resolved;
    const bool melee = mode_ == Mode::Melee || mode_ == Mode::MeleeUltimate;
    const bool piercing = !melee && magic.RangedAttackForm == BattleAttackForm::Ranged
        && (magic.AttackAreaType == 1 || magic.AttackAreaType == 2);
    const auto effect = [&](BattleVfxPhase phase, int age, int duration, Pointf anchor,
        float angle = 0, float reveal = 1.0f, float opacity = 1.0f)
    {
        if (age < 0 || age >= duration) return;
        const float alpha = opacity * (phase == BattleVfxPhase::Flight ? std::min(1.0f, (age + 1) / 4.0f) : 1.0f);
        drawBattleWugongSprite(profile, phase, age, duration, anchor, battleFormVfxScale(melee ? BattleAttackForm::Melee : magic.RangedAttackForm), angle, reveal, alpha, piercing);
    };
    const int meleeAge = frame_ % 48;
    if (melee && meleeAge >= 16 && meleeAge < 16 + BattleGroundSlamDurationFrames)
    {
        BattleGroundSlamWave wave;
        wave.ageFrames = meleeAge - 16;
        wave.color = profile.color;
        wave.ultimate = mode_ == Mode::MeleeUltimate;
        wave.radius = wave.ultimate ? 118 : 64;
        wave.durationFrames = wave.ultimate ? 20 : 12;
        wave.eftId = wave.ultimate ? EFT_GROUND_SLAM : EFT_MELEE_CONTACT;
        if (wave.ageFrames < wave.durationFrames)
        drawBattleGroundSlam(wave, [&](Pointf p) -> std::optional<Pointf> {
            return Pointf{x + 200 + p.x * .6f, y + 70 + (p.y * .5f - p.z) * .6f};
        });
    }
    const bool conduction = magic.RangedAttackForm == BattleAttackForm::Chain;
    dummy({float(x + (melee ? 166 : 52)), float(y) + BattleQiHeight});
    if (melee || !conduction) dummy({float(x + 230), float(y) + BattleQiHeight});
    if (melee)
    {
        const int age = meleeAge;
        effect(BattleVfxPhase::Cast, age - 8, 12, {float(x + 190), float(y)});
        if (age >= 16 && age < 16 + BattleMeleeStrikeFrames)
        {
            BattleAttackEffect strike;
            strike.AttackForm = BattleAttackForm::Melee;
            strike.WugongVfx = profile;
            strike.WugongPhase = BattleVfxPhase::Strike;
            strike.SourceUnitId = 0;
            strike.LaunchMuzzle = {float(x + 190), float(y)};
            strike.Pos = {float(x + 218), float(y)};
            strike.RenderDirection = {1, 0};
            strike.Frame = age - 16;
            strike.TotalFrame = BattleMeleeStrikeFrames;
            drawBattleAttackEffect(strike, strike.Pos, [](Pointf p, Pointf) -> std::optional<BattleVfxProjection> {
                return BattleVfxProjection{{p.x, p.y + BattleQiHeight - p.z}, 0, 1};
            });
        }
        return;
    }
    if (conduction)
    {
        effect(BattleVfxPhase::Cast, frame_ - 8, 16, {float(x + 78), float(y)});
        Pointf previous{float(x + 78), float(y) + BattleQiHeight};
        const int count = magic.BattleConduction.bounceCount;
        for (int hop = 0; hop <= count; ++hop)
        {
            const Pointf target{float(x + 120) + 140.0f * hop / std::max(1, count),
                float(y) + BattleQiHeight + (hop % 2 == 0 ? 10.0f : -20.0f)};
            dummy(target);
            const int reduction = std::min(FinalDamageReductionCapPct, hop * magic.BattleConduction.damageReductionPerBouncePct);
            Font::getInstance()->draw(std::format("{}%", 100 - reduction), 14,
                int(target.x) - 16, int(target.y) + 8, ChessUiStyle::muted);
            const int age = frame_ - 16 - hop * 2;
            if (age >= 0 && age < 8)
            {
                BattleAttackEffect chain;
                chain.WugongVfx = profile;
                chain.VisualEffectId = profile.flightEftId;
                chain.AttackForm = BattleAttackForm::Chain;
                chain.TravelOrigin = previous;
                chain.TravelTarget = target;
                chain.Frame = age;
                chain.TotalFrame = 8;
                drawBattleAttackEffect(chain, target, [](Pointf p, Pointf d) -> std::optional<BattleVfxProjection> {
                    return BattleVfxProjection{{p.x, p.y - p.z}, std::atan2(d.y, d.x), 1};
                });
            }
            effect(BattleVfxPhase::Impact, age - 2, 10, target - Pointf{0, BattleQiHeight});
            previous = target;
        }
        return;
    }
    effect(BattleVfxPhase::Cast, frame_ - 8, 16, {float(x + 78), float(y)});
    const float speed = 12 * magic.BattleProjectileSpeedPct / 100.0f;
    const int travelFrames = int(std::ceil(152 / speed));
    if (frame_ >= 16 && frame_ < 16 + travelFrames)
    {
        previewFlight(profile, frame_ - 16, {float(x + (magic.RangedAttackForm == BattleAttackForm::Ring ? 52 : 78)), float(y)}, {1, 0},
            std::min(152.0f, (frame_ - 16) * speed), magic.RangedAttackForm, travelFrames);
        if (mode_ == Mode::MultiHit)
            for (float angle : explicitFlankAngles(content_, magic.ID))
                previewFlight(profile, frame_ - 16, {float(x + 78), float(y)},
                    {std::cos(angle), std::sin(angle)}, (frame_ - 16) * speed, magic.RangedAttackForm, travelFrames);
    }
    const int hits = mode_ == Mode::MultiHit ? 3 : 1;
    for (int hit = 0; hit < hits; ++hit)
        effect(BattleVfxPhase::Impact, frame_ - 16 - travelFrames - hit * 3, 10,
            {float(x + 230), float(y)}, 0, 1, 1.0f / (1 + hit * .35f));

}

void BattleEffectsPreview::drawCrowd()
{
    using namespace ChessUiStyle;
    auto* engine = Engine::getInstance();
    const auto screen = [](Pointf p) -> Pointf { return {24 + p.x * .72f, 100 + p.y * .5f - p.z * .72f}; };
    const auto project = [&](Pointf p, Pointf direction) -> std::optional<BattleVfxProjection> {
        const auto a = screen(p), b = screen(p + direction);
        return BattleVfxProjection{a, std::atan2(b.y - a.y, b.x - a.x), .72f};
    };
    struct Actor { int roleId{}, skillId{}, age{}; Pointf foot, facing; };
    std::vector<Actor> actors;
    std::vector<BattleAttackEffect> effects;
    std::vector<BattleGroundSlamWave> slams;
    std::vector<BattleFogLight> lights;
    std::vector<Pointf> allies;
    for (int i = 0; i < 20 && page_ * 20 + i < static_cast<int>(casts_.size()); ++i)
    {
        const auto [roleId, magicId, melee] = casts_[page_ * 20 + i];
        const auto& magic = *content_.magic(magicId);
        const auto profile = *battleWugongVfxProfile(magic.BattleVisualEffectID);
        const int team = i / 10, column = i % 10 / 5, row = i % 5;
        const float sign = team == 0 ? 1.0f : -1.0f;
        const Pointf foot{melee ? 850 - sign * (80 + column * 110.0f) : 850 - sign * (430 + column * 125.0f),
            140 + row * 180.0f};
        const Pointf target = foot + Pointf{sign * (melee ? 100.0f : 510.0f), 0};
        const int age = (frame_ + i * 11) % 90;
        actors.push_back({roleId, magicId, age, foot, {sign, 0}});
        allies.push_back(foot);
        const auto add = [&](BattleAttackEffect effect) {
            const auto sourceLights = battleAttackLights(effect, effect.Pos);
            lights.insert(lights.end(), sourceLights.begin(), sourceLights.end());
            effects.push_back(std::move(effect));
        };
        if (age >= 6 && age < 14)
        {
            BattleAttackEffect cast;
            cast.AttackForm = melee ? BattleAttackForm::Melee : magic.RangedAttackForm;
            cast.WugongVfx = profile;
            cast.VisualEffectId = magic.BattleVisualEffectID;
            cast.WugongPhase = BattleVfxPhase::Cast;
            cast.Frame = age - 6;
            cast.TotalFrame = 8;
            cast.Pos = foot + Pointf{sign * BattleQiHandReach, 0};
            cast.RenderDirection = {sign, 0};
            add(cast);
        }
        if (melee && age >= 14 && age < 26)
        {
            BattleAttackEffect hit;
            hit.AttackForm = BattleAttackForm::Melee;
            hit.WugongVfx = profile;
            hit.WugongPhase = BattleVfxPhase::Strike;
            hit.Frame = age - 14;
            hit.TotalFrame = 12;
            hit.Pos = target;
            hit.SourceUnitId = i;
            hit.LaunchMuzzle = foot + Pointf{sign * BattleQiHandReach, 0};
            hit.RenderDirection = {sign, 0};
            add(hit);
            BattleVisualEvent event;
            event.type = BattleVisualEventType::ProjectileHit;
            event.attackForm = KysChess::Battle::BattleAttackForm::Melee;
            event.effectId = i;
            event.sourceUnitId = i;
            event.visualEffectId = magic.BattleVisualEffectID;
            BattleGroundSlam slam;
            slam.addImpact(event, target);
            auto wave = slam.waves().front();
            wave.ageFrames = age - 14;
            slams.push_back(wave);
        }
        if (melee || age < 14) continue;
        const float speed = 12 * magic.BattleProjectileSpeedPct / 100.0f;
        const int flightFrames = magic.RangedAttackForm == BattleAttackForm::Chain ? 2 : int(std::ceil(510 / speed));
        const int flightAge = age - 14;
        if (flightAge < flightFrames || (magic.RangedAttackForm == BattleAttackForm::Chain && flightAge < 8))
        {
            BattleAttackEffect flight;
            flight.VisualAttackId = i;
            flight.VisualEffectId = magic.BattleVisualEffectID;
            flight.WugongVfx = profile;
            flight.Frame = flightAge;
            flight.TotalFrame = magic.RangedAttackForm == BattleAttackForm::Chain ? 8 : flightFrames;
            flight.AttackForm = magic.RangedAttackForm;
            flight.RenderDirection = {sign, 0};
            flight.HasLaunchPose = flight.AttackForm == BattleAttackForm::Ranged;
            flight.LaunchMuzzle = foot + Pointf{sign * BattleQiHandReach, 0};
            flight.TravelOrigin = magic.RangedAttackForm == BattleAttackForm::Ring ? foot : flight.LaunchMuzzle;
            flight.TravelTarget = target;
            flight.Pos = flight.TravelOrigin + Pointf{sign * std::min(510.0f, flightAge * speed), 0};
            add(flight);
            if (flight.AttackForm == BattleAttackForm::Chain)
                for (int hop = 1; hop <= magic.BattleConduction.bounceCount; ++hop)
                {
                    const int hopAge = flightAge - hop * 2;
                    if (hopAge < 0 || hopAge >= 6) continue;
                    auto chain = flight;
                    chain.Frame = hopAge;
                    chain.TotalFrame = 6;
                    chain.TravelOrigin = target + Pointf{0, float((hop - 1) * 70)};
                    chain.TravelTarget = target + Pointf{0, float(hop * 70)};
                    add(chain);
                }
        }
        if (flightAge >= flightFrames && flightAge < flightFrames + 10 && !isBattleWave(magic.RangedAttackForm))
        {
            BattleAttackEffect impact;
            impact.AttackForm = magic.RangedAttackForm;
            impact.WugongVfx = profile;
            impact.WugongPhase = BattleVfxPhase::Impact;
            impact.Frame = flightAge - flightFrames;
            impact.TotalFrame = 10;
            impact.Pos = target;
            impact.ImpactPosition = target;
            impact.ImpactFrames = std::max(0, BattleImpactLightFrames - impact.Frame);
            impact.RenderDirection = {sign, 0};
            add(impact);
        }
    }
    lighting_.update(allies, 450, lights);
    auto* ground = TextureManager::getInstance()->getTexture("battle-earth", 21);
    ground->load();
    Engine::setColor(ground->getTexture(), {150, 154, 160, 255});
    Rect destination{24, 80, 1232, 532};
    engine->renderTexture(ground->getTexture(), nullptr, &destination);
    std::vector<Pointf> world;
    std::vector<FPoint> positions, uv;
    std::vector<int> indices;
    constexpr int Columns = 54, Rows = 36;
    for (int y = 0; y <= Rows; ++y)
        for (int x = 0; x <= Columns; ++x)
        {
            const float u = float(x) / Columns, v = float(y) / Rows;
            const Pointf p{u * 1232 / .72f, (v * 532 - 20) * 2};
            world.push_back(p);
            const auto q = screen(p);
            positions.push_back({q.x, q.y});
            uv.push_back({u * ground->w, v * ground->h});
            if (x < Columns && y < Rows)
            {
                const int a = y * (Columns + 1) + x, b = a + Columns + 1;
                indices.insert(indices.end(), {a, a + 1, b + 1, b + 1, b, a});
            }
        }
    drawBattleSurfaceLight(ground->getTexture(), lighting_, world, positions, uv, indices, true);
    for (const auto& effect : effects)
        if (isBattleWave(effect.AttackForm)) drawBattleWave(effect, screen);
    for (const auto& slam : slams)
        drawBattleGroundSlam(slam, [&](Pointf p) -> std::optional<Pointf> { return screen(p); });
    std::ranges::sort(actors, {}, [](const Actor& actor) { return actor.foot.y; });
    for (const auto& actor : actors)
    {
        const auto& role = *content_.role(actor.roleId);
        const auto& magic = *content_.magic(actor.skillId);
        const auto& frames = fight_frames_.at(role.HeadID);
        const int style = actor.age >= 6 && actor.age < 20 ? magic.MagicType : -1;
        const int pic = BattleSceneRenderMath::calRenderUnitPic(frames, actor.facing, style, std::max(0, (actor.age - 6) / 2));
        auto* texture = TextureManager::getInstance()->getTexture(std::format("fight/fight{:03}", role.HeadID), pic);
        texture->load();
        const auto anchor = screen(actor.foot);
        const auto render = BattleSceneRenderMath::directionalSpriteRenderPosition({anchor.x, anchor.y},
            {float(texture->w), float(texture->h)}, {float(texture->dx), float(texture->dy)}, {.72f, .72f}, 0);
        TextureManager::getInstance()->renderTexture(texture, int(render.x), int(render.y),
            TextureManager::RenderInfo{lighting_.spriteLight(actor.foot, {255, 255, 255, 255}), 255, .72, .72});
        drawBattleActorLight(*texture, lighting_, actor.foot, {1, 0}, screen, 255);
        Font::getInstance()->draw(magic.Name, 14,
            int(anchor.x) - Font::getTextDrawSize(magic.Name) * 7, int(anchor.y) + 4, ink);
    }
    for (const auto& effect : effects)
        if (!isBattleWave(effect.AttackForm)) drawBattleAttackEffect(effect, effect.Pos, project);
    Font::getInstance()->draw("全棋池逐招輪播 · 共用正式光照與特效渲染 · 素材／呈現預覽", 16, 40, 590, ink);
}

void BattleEffectsPreview::drawBackground()
{
    using namespace ChessUiStyle;
    Engine::getInstance()->fillColor({25, 27, 29, 255}, 0, 0, 1280, 720);
    auto* font = Font::getInstance();
    font->draw(statusMode_ ? "狀態特效預覽" : "武功特效預覽", 24, 24, 16, gold);
    font->draw(std::format("{}／{}頁 · {}幀", page_ + 1,
        pageCount(), frame_), 14, 1012, 26, muted);
    if (!statusMode_ && mode_ == Mode::Crowd) drawCrowd();
    else if (!statusMode_ && skills_.size() == 1)
    {
        const auto& magic = *content_.magic(skills_.front());
        font->draw(std::format("{} · {}", magic.ID, magic.Name), 24, 64, 92, ink);
        drawProjectile(magic, 420, 310);
        font->draw("素材時間軸，不執行傷害結算；使用SQL投遞設定及正式渲染器", 18, 64, 554, muted);
        if (isBattleWave(magic.RangedAttackForm))
            font->draw("亮脊代表波前；判定掃過前後幀並計入角色身體半徑，外圍柔光不增加範圍", 18, 64, 582, muted);
    }
    else for (int i = 0; i < 8; ++i)
    {
        const int x = 16 + i % 4 * 316, y = 72 + i / 4 * 276;
        // 特效畫在邏輯主紋理，底板也立即提交；文字及控制列仍走 UI 佇列。
        Engine::getInstance()->fillRoundedRect(panelFill, x, y, 300, 260, Spacing::panelCorner);
        const bool light = i % 2 != 0;
        Engine::getInstance()->fillColor(light ? Color{111, 104, 90, 255} : Color{33, 39, 45, 255}, x + 8, y + 47, 284, 185);
        if (statusMode_)
        {
            font->draw(StatusNames[page_ * 8 + i], 20, x + 16, y + 12, ink);
            dummy({float(x + 150), float(y + 212)});
            drawBattleVfxSprites(statuses_.sprites(i), {float(x + 150), float(y + 212)});
            if (page_ * 8 + i == 24 && frame_ >= 36 && frame_ < 54)
            {
                const std::array block{BattleVfxSprite{EFT_BLOCK, frame_ - 36, {}, 1, 1, 18}};
                drawBattleVfxSprites(block, {float(x + 150), float(y + 212)});
            }
            Engine::getInstance()->fillColor(positive, x + 126, y + 104, 48, 6);
            Engine::getInstance()->fillColor(context, x + 126, y + 112, 36, 6);
            Engine::getInstance()->fillColor(gold, x + 126, y + 120, 24, 6);
            font->draw(frame_ < 12 ? "準備" : frame_ < 78 ? "生效／維持／觸發" : "解除／治療／消散", 14, x + 16, y + 238, muted);
        }
        else
        {
            const int index = page_ * 8 + i;
            if (index >= static_cast<int>(skills_.size())) continue;
            const auto& magic = *content_.magic(skills_[index]);
            font->draw(std::format("{} · {}", magic.ID, magic.Name), 18, x + 16, y + 12, ink);
            drawProjectile(magic, x, y + 142);
            font->draw(mode_ == Mode::Melee ? "近戰短擊 · 手部出招／地面接觸"
                : mode_ == Mode::MeleeUltimate ? "近戰絕招 · 短擊／地面衝擊"
                : magic.RangedAttackForm == BattleAttackForm::Chain ? "連鎖 · 逐跳衰減"
                : magic.RangedAttackForm == BattleAttackForm::Fan ? "扇形 · 向前掃過"
                : magic.RangedAttackForm == BattleAttackForm::Ring ? "環形 · 由自身向外擴張"
                : mode_ == Mode::MultiHit ? "主彈連擊 · 保留招式側翼"
                : frame_ < 16 ? "起手" : frame_ < 48 ? "飛行彈道" : frame_ < 64 ? "接觸／貫穿" : "消散", 14, x + 16, y + 238, muted);
        }
    }
    panel(24, 632, 1232, 72);
}

UiTask<void> showBattleEffectsPreview(UiFlow& ui, int initialSkillId)
{
    auto content = ChessApplicationSessionHost::instance().contentFor(Difficulty::Normal);
    if (!content->magic(initialSkillId)) initialSkillId = -1;
    ScenePreloader::LoadQueue loads;
    for (int id : {EFT_HEAL, EFT_BLOCK, EFT_CUE_POSITIVE, EFT_CUE_CLEANSE,
        EFT_CUE_SWORD, EFT_CUE_GUARDIAN, EFT_CUE_FIRE})
        loads.addTextureGroup("角色回饋", std::format("eft/eft{:03}", id));
    std::set<int> effects;
    for (const auto& [id, magic] : content->magics())
    {
        if (initialSkillId >= 0 && id != initialSkillId) continue;
        collectBattleVfxAssets(effects, magic.BattleVisualEffectID, isBattleWave(magic.RangedAttackForm));
    }
    for (int id : effects) loads.addTextureGroup("武功分鏡與波前", std::format("eft/eft{:03}", id));
    for (int id : {EFT_MELEE_CONTACT, EFT_GROUND_SLAM})
        loads.addTextureGroup("落點與氣浪", std::format("eft/eft{:03}", id));
    loads.addTextureGroup("預覽地面", "battle-earth");
    for (int roleId : content->poolRoleIds())
    {
        const auto& role = *content->role(roleId);
        if (initialSkillId < 0 || std::ranges::find(role.MagicID, initialSkillId) != std::end(role.MagicID))
            loads.addTextureGroup("棋池角色", std::format("fight/fight{:03}", role.HeadID));
    }
    for (int id = BattleStatusFirstEft; id <= BattleStatusLastEft; ++id)
        loads.addTextureGroup("輕量狀態分鏡", std::format("eft/eft{:03}", id));
    co_await ScenePreloader::showPromptAndPreload(ui, "正在載入特效預覽…", std::move(loads));
    BattleEffectsPreview view(*content, initialSkillId);
    co_await ui.run(view, view.playback(ui));
}
