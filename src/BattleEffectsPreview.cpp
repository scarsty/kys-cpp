#include "BattleEffectsPreview.h"
#include "BattleVfxRenderer.h"
#include "BattleGroundSlam.h"
#include "BattlePresentationEffects.h"
#include "BattleSceneRenderMath.h"
#include "Button.h"
#include "ChessApplicationSessionHost.h"
#include "ChessGameContent.h"
#include "ChessUiStyle.h"
#include "ScenePreloader.h"

#include <array>
#include <format>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{
constexpr std::array StatusNames{"中毒", "流血", "眩暈", "封內", "寒毒", "枯骨", "七星", "化勁",
    "刺目", "無影落空", "傷害抵擋", "單次承傷上限", "戰意", "真氣", "毒爆蓄積", "無影",
    "劍意護身", "下次暴擊（內部提示）", "狂暴", "化功", "護盾與破裂", "治療", "回內", "淨化"};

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

void previewFlight(const BattleVfxProfile& profile, int age, Pointf muzzle, Pointf direction, float distance)
{
    BattleAttackEffect projectile;
    projectile.Frame = age;
    projectile.TotalFrame = 120;
    projectile.HasLaunchPose = true;
    projectile.RenderDirection = direction;
    projectile.VisualEffectId = profile.flightEftId;
    projectile.WugongVfx = profile;
    projectile.Pos = direction * distance;
    for (int lag = 2; lag >= 1; --lag)
    {
        const auto old = direction * std::max(0.0f, distance - lag * 5);
        projectile.Trail.push_back({old, lag, direction, battleProjectileReveal(projectile, old)});
    }
    const float angle = std::atan2(direction.y, direction.x);
    for (const auto& sample : battleAttackSpriteSamples(projectile, projectile.Pos))
    {
        const Pointf anchor = muzzle + Pointf{sample.position.x, sample.position.y};
        drawBattleWugongSprite(profile, BattleVfxPhase::Flight, age, 120, anchor,
            1, angle, sample.reveal, sample.alpha / 255.0f, true);
    }
    drawBattleVfxLight(muzzle + projectile.Pos + Pointf{0, 60},
        profile.color, 42, .2f);
}
}

BattleEffectsPreview::BattleEffectsPreview(const ChessGameContent& content) : content_(content)
{
    setBackgroundPolicy(UiBackground::None);
    for (const auto& [id, magic] : content.magics())
        if (id >= 0 && !magic.Name.empty()) skills_.push_back(id);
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
    constexpr std::array labels{"近戰短擊", "近戰絕招", "遠程單發", "三發／六脈齊射", "10 對 10"};
    constexpr std::array positions{276, 388, 500, 612, 788};
    constexpr std::array widths{104, 104, 104, 168, 96};
    for (size_t i = 0; i < mode_buttons_.size(); ++i)
    {
        auto* mode = mode_buttons_[i] = addChild<Button>();
        mode->setText(labels[i]).setFontSize(18).setFlatStyle(widths[i], 36).setPosition(positions[i], 16);
        onClick(*mode, [this, i] { setMode(static_cast<Mode>(i)); });
    }
    setMode(Mode::Single);
    onBack(resultAction(0));
    reset();
}

void BattleEffectsPreview::setMode(Mode mode)
{
    mode_ = mode;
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
    return statusMode_ ? 3 : (static_cast<int>(skills_.size()) + 7) / 8;
}

void BattleEffectsPreview::advance()
{
    std::array<BattleStatusVfxUnit, 8> units;
    std::vector<BattleLogEvent> logs;
    for (int i = 0; i < 8; ++i)
    {
        auto& unit = units[i];
        unit.unitId = i;
        const int index = (statusMode_ ? page_ : 0) * 8 + i;
        if (frame_ >= 12 && frame_ < 78)
        {
            if (index < 20) unit.marks[index] = index < 2 ? 3 : 1;
            if (index == 20) { unit.shield = 100; unit.statusShield = 20; unit.staggerShield = 30; }
            if (index == 23 && frame_ < 36) unit.marks[static_cast<size_t>(BattleStatusKind::Poison)] = 3;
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
    }
    statuses_.synchronize(frame_, units, logs);
}

UiTask<void> BattleEffectsPreview::playback(UiFlow& ui)
{
    for (;;)
    {
        co_await ui.nextFrame();
        co_await ui.nextFrame();
        if (paused_) continue;
        step();
    }
}

void BattleEffectsPreview::step()
{
    if (++frame_ >= 120) reset();
    else advance();
}

void BattleEffectsPreview::drawProjectile(int effectId, int x, int y)
{
    const auto resolved = battleWugongVfxProfile(effectId);
    assert(resolved);
    const auto& profile = *resolved;
    const bool melee = mode_ == Mode::Melee || mode_ == Mode::MeleeUltimate;
    const bool piercing = profile.family == BattleVfxFamily::Finger;
    const auto effect = [&](BattleVfxPhase phase, int age, int duration, Pointf anchor,
        float angle = 0, float reveal = 1.0f, float opacity = 1.0f)
    {
        if (age < 0 || age >= duration) return;
        const float alpha = opacity * (phase == BattleVfxPhase::Flight ? std::min(1.0f, (age + 1) / 4.0f) : 1.0f);
        drawBattleVfxLight(anchor + Pointf{0, 60}, profile.color,
            phase == BattleVfxPhase::Flight ? 55 : 85,
            (phase == BattleVfxPhase::Flight ? .3f : 1 - age / float(duration)) * opacity);
        drawBattleWugongSprite(profile, phase, age, duration, anchor, 1, angle, reveal, alpha, piercing);
    };
    const int meleeAge = frame_ % 48;
    if (mode_ == Mode::MeleeUltimate && meleeAge >= 16 && meleeAge < 16 + BattleGroundSlamDurationFrames)
    {
        BattleGroundSlamWave wave;
        wave.ageFrames = meleeAge - 16;
        wave.color = profile.color;
        drawBattleProjectedVfx(BattleGroundSlam::geometry(wave), [&](Pointf p) -> std::optional<Pointf> {
            return Pointf{x + 200 + p.x * .6f, y + 70 + (p.y * .5f - p.z) * .6f};
        });
    }
    dummy({float(x + (melee ? 166 : 52)), float(y + 70)});
    dummy({float(x + 230), float(y + 70)});
    if (melee)
    {
        const int age = meleeAge;
        effect(BattleVfxPhase::Cast, age - 8, 12, {float(x + 190), float(y)});
        effect(BattleVfxPhase::Strike, age - 16, 10, {float(x + 218), float(y)});
        return;
    }
    effect(BattleVfxPhase::Cast, frame_ - 8, 16, {float(x + 78), float(y)});
    const int count = mode_ == Mode::Volley ? (effectId == EFT_MERIDIAN_PROJECTILE ? 6 : 3) : 1;
    if (frame_ >= 16 && frame_ < (piercing ? 60 : 48))
    {
        for (int shot = 0; shot < count; ++shot)
        {
            const float angle = (shot - (count - 1) * .5f) * .10f;
            const Pointf direction{std::cos(angle), std::sin(angle)};
            const float distance = (frame_ - 16) * 4.8f;
            previewFlight(profile, frame_ - 16, {float(x + 78), float(y)}, direction, distance);
        }
    }
    effect(BattleVfxPhase::Impact, frame_ - 48, 16, {float(x + 230), float(y)});
}

void BattleEffectsPreview::drawCrowd()
{
    using namespace ChessUiStyle;
    auto* engine = Engine::getInstance();
    engine->fillRoundedRect(panelFill, 16, 72, 1248, 548, Spacing::panelCorner);
    engine->fillColor({48, 52, 50, 255}, 24, 80, 1232, 532);
    constexpr std::array skills{17, 22, 49, 40, 59, 26, 66, 80, 47, 5};
    for (int team = 0; team < 2; ++team)
        for (int i = 0; i < 10; ++i)
        {
            const Pointf foot{float(team == 0 ? 140 + i % 2 * 128 : 1140 - i % 2 * 128),
                float(208 + i / 2 * 82)};
            dummy(foot);
            const int left = int(foot.x) - 24, top = int(foot.y) - 108;
            engine->fillColor(team == 0 ? positive : negative, left, top, 48, 6);
            engine->fillColor(context, left, top + 8, 34, 6);
            engine->fillColor(gold, left, top + 16, 24, 6);
            const auto profile = battleWugongVfxProfile(content_.magic(skills[i])->BattleVisualEffectID);
            assert(profile);
            const int age = (frame_ + i * 7 + team * 19) % 72;
            if (age < 8 || age >= 64) continue;
            const int count = profile->flightEftId == EFT_MERIDIAN_PROJECTILE ? 6 : 3;
            const float forward = team == 0 ? 1.0f : -1.0f;
            for (int shot = 0; shot < count; ++shot)
            {
                const float angle = (team == 0 ? 0.0f : float(M_PI)) + (shot - (count - 1) * .5f) * .07f;
                const Pointf direction{std::cos(angle), std::sin(angle)};
                const float distance = (age - 8) * 13.0f;
                const Pointf muzzle = foot + Pointf{forward * 26, -65};
                previewFlight(*profile, age - 8, muzzle, direction, distance);
            }
        }
    Font::getInstance()->draw("20 人呈現壓力預覽 · 一般三發／六脈六發 · 使用正式素材與寬度；不作戰鬥結算", 16, 40, 590, ink);
}

void BattleEffectsPreview::drawBackground()
{
    using namespace ChessUiStyle;
    Engine::getInstance()->fillColor({25, 27, 29, 255}, 0, 0, 1280, 720);
    auto* font = Font::getInstance();
    font->draw(statusMode_ ? "狀態特效預覽" : "武功特效預覽", 24, 24, 16, gold);
    font->draw(std::format("第{}／{}頁 · {}／120幀 · {}", page_ + 1,
        pageCount(), frame_, paused_ ? "已暫停" : "播放中"), 14, 904, 26, muted);
    if (!statusMode_ && mode_ == Mode::Crowd) drawCrowd();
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
            drawProjectile(magic.BattleVisualEffectID, x, y + 142);
            font->draw(mode_ == Mode::Melee ? "近戰短擊 · 手前起手／定點接觸"
                : mode_ == Mode::MeleeUltimate ? "近戰絕招 · 招式短擊／地面氣浪"
                : mode_ == Mode::Volley ? (magic.BattleVisualEffectID == EFT_MERIDIAN_PROJECTILE ? "六脈六發齊射" : "遠程三發齊射")
                : frame_ < 16 ? "起手" : frame_ < 48 ? "飛行彈道" : frame_ < 64 ? "接觸／貫穿" : "消散", 14, x + 16, y + 238, muted);
        }
    }
    panel(24, 632, 1232, 72);
}

UiTask<void> showBattleEffectsPreview(UiFlow& ui)
{
    auto content = ChessApplicationSessionHost::instance().contentFor(Difficulty::Normal);
    ScenePreloader::LoadQueue loads;
    for (int id = 221; id <= 228; ++id) loads.addTextureGroup("原創彈道", std::format("eft/eft{:03}", id));
    for (int id = BattleWugongFirstEft; id <= BattleWugongLastEft; ++id)
        loads.addTextureGroup("原創武功分鏡", std::format("eft/eft{:03}", id));
    for (int id = BattleStatusFirstEft; id <= BattleStatusLastEft; ++id)
        loads.addTextureGroup("輕量狀態分鏡", std::format("eft/eft{:03}", id));
    co_await ScenePreloader::showPromptAndPreload(ui, "正在載入特效預覽…", std::move(loads));
    BattleEffectsPreview view(*content);
    co_await ui.run(view, view.playback(ui));
}
