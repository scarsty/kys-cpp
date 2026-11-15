#include "BattleEffectsPreview.h"
#include "BattleVfxRenderer.h"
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
constexpr std::array StatusNames{"眩暈", "封內", "中毒", "流血", "寒毒", "護盾與破裂", "治療與回內", "淨化"};
constexpr std::array StatusKinds{BattleStatusKind::Stun, BattleStatusKind::MpBlocked,
    BattleStatusKind::Poison, BattleStatusKind::Bleed, BattleStatusKind::ColdPoison};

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
    button("上一頁", 44, [this] { page_ = (page_ + (static_cast<int>(skills_.size()) + 7) / 8 - 1)
        % ((static_cast<int>(skills_.size()) + 7) / 8); reset(); });
    button("下一頁", 216, [this] { page_ = (page_ + 1) % ((static_cast<int>(skills_.size()) + 7) / 8); reset(); });
    button("武功／狀態", 388, [this] { statusMode_ = !statusMode_; reset(); });
    button("暫停／播放", 560, [this] { paused_ = !paused_; });
    button("逐幀", 732, [this] { paused_ = true; step(); });
    button("重新播放", 904, [this] { reset(); });
    button("返回", 1076, resultAction(0));
    onBack(resultAction(0));
    reset();
}

void BattleEffectsPreview::reset()
{
    frame_ = 0;
    statuses_.clear();
    advance();
}

void BattleEffectsPreview::advance()
{
    std::array<BattleStatusVfxUnit, 8> units;
    std::vector<BattleLogEvent> logs;
    for (int i = 0; i < 8; ++i)
    {
        auto& unit = units[i];
        unit.unitId = i;
        if (frame_ >= 12 && frame_ < 78)
        {
            if (i < 5) unit.marks[static_cast<size_t>(StatusKinds[i])] = i == 2 || i == 3 ? 3 : 1;
            if (i == 5) { unit.shield = 100; unit.statusShield = 20; unit.staggerShield = 30; }
            if (i == 7) unit.marks[static_cast<size_t>(BattleStatusKind::Poison)] = 3;
        }
        if ((frame_ == 36 || frame_ == 54) && (i == 2 || i == 3))
        {
            BattleLogEvent tick;
            tick.type = BattleLogEventType::Damage;
            tick.targetUnitId = i;
            tick.amount = 20;
            tick.damageKind = i == 2 ? BattleDamageKind::Poison : BattleDamageKind::Bleed;
            logs.push_back(tick);
        }
        if (frame_ == 78 && (i == 6 || i == 7))
        {
            BattleLogEvent heal;
            heal.targetUnitId = i;
            heal.type = BattleLogEventType::Heal;
            heal.amount = 80;
            logs.push_back(heal);
            if (i == 7) { heal.type = BattleLogEventType::Status; heal.statusId = BattleStatusSemanticId::StatusRemoved; logs.push_back(heal); }
        }
        if (frame_ == 84 && i == 6)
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

void BattleEffectsPreview::drawProjectile(int skillId, int magicType, int x, int y)
{
    const auto profile = battleWugongVfxProfile(skillId, magicType);
    const bool generated = usesModernBattleEffect(skillId);
    const bool piercing = skillId == 17 || skillId == 49 || skillId == 59 || skillId == 75;
    const auto effect = [&](BattleVfxPhase phase, int age, int duration, Pointf anchor, float length = 1.0f)
    {
        if (age < 0 || age >= duration) return;
        if (!generated) { drawBattleVfx(battleWugongVfx(profile, phase, age, duration, piercing), anchor, 1, 0, length); return; }
        const int id = phase == BattleVfxPhase::Cast ? battleCastEffectId(skillId, -1)
            : phase == BattleVfxPhase::Flight ? battleProjectileEffectId(skillId, -1)
            : skillId == 49 ? EFT_MERIDIAN_IMPACT : EFT_QI_IMPACT;
        const auto path = std::format("eft/eft{:03}", id);
        auto* textures = TextureManager::getInstance();
        const int frames = textures->getTextureGroupCount(path);
        const int index = phase == BattleVfxPhase::Flight ? age % frames : std::min(age, frames - 1);
        auto* tex = textures->getTexture(path, index);
        const auto command = BattleSceneRenderMath::directionalSpriteRenderPosition(
            {anchor.x, anchor.y}, {float(tex->w), float(tex->h)}, {float(tex->dx), float(tex->dy)}, {length, 1}, 0);
        textures->renderTexture(tex, int(command.x), int(command.y),
            TextureManager::RenderInfo{{255, 255, 255, 255}, 255, length, 1});
    };
    effect(BattleVfxPhase::Cast, frame_ - 10, 10, {float(x + 40), float(y)});
    if (frame_ >= 16 && frame_ < 64)
    {
        const float distance = (frame_ - 16) * 4.6f;
        BattleAttackEffect projectile;
        projectile.HasLaunchPose = true;
        projectile.RenderDirection = {1, 0};
        projectile.VisualEffectId = battleProjectileEffectId(skillId, -1);
        if (!generated) projectile.WugongVfx = profile;
        effect(BattleVfxPhase::Flight, frame_ - 16, 60, {x + 40 + distance, float(y)},
            battleProjectileLengthScale(projectile, {distance, 0}));
    }
    effect(BattleVfxPhase::Impact, frame_ - 58, 20, {float(x + 230), float(y)});
}

void BattleEffectsPreview::drawBackground()
{
    using namespace ChessUiStyle;
    Engine::getInstance()->fillColor({25, 27, 29, 255}, 0, 0, 1280, 720);
    auto* font = Font::getInstance();
    font->draw(statusMode_ ? "狀態特效預覽" : "武功彈道與命中預覽", 24, 24, 16, gold);
    font->draw(std::format("第{}／{}頁 · {}種武功 · {}／120幀 · {}", page_ + 1,
        (skills_.size() + 7) / 8, skills_.size(), frame_, paused_ ? "已暫停" : "播放中"), 16, 736, 22, muted);
    for (int i = 0; i < 8; ++i)
    {
        const int x = 16 + i % 4 * 316, y = 72 + i / 4 * 276;
        // 特效畫在邏輯主紋理，底板也立即提交；文字及控制列仍走 UI 佇列。
        Engine::getInstance()->fillRoundedRect(panelFill, x, y, 300, 260, Spacing::panelCorner);
        const bool light = i % 2 != 0;
        Engine::getInstance()->fillColor(light ? Color{111, 104, 90, 255} : Color{33, 39, 45, 255}, x + 8, y + 47, 284, 185);
        if (statusMode_)
        {
            font->draw(StatusNames[i], 20, x + 16, y + 12, ink);
            dummy({float(x + 150), float(y + 212)});
            drawBattleVfx(statuses_.geometry(i), {float(x + 150), float(y + 212)});
            font->draw(frame_ < 12 ? "準備" : frame_ < 78 ? "生效／維持／觸發" : "解除／治療／消散", 14, x + 16, y + 238, muted);
        }
        else
        {
            const int index = page_ * 8 + i;
            if (index >= static_cast<int>(skills_.size())) continue;
            const auto& magic = *content_.magic(skills_[index]);
            font->draw(std::format("{} · {}", magic.ID, magic.Name), 18, x + 16, y + 12, ink);
            dummy({float(x + 230), float(y + 212)});
            drawProjectile(magic.ID, magic.MagicType, x, y + 142);
            font->draw(frame_ < 16 ? "起手" : frame_ < 58 ? "彈道" : frame_ < 78 ? "接觸／貫穿" : "消散", 14, x + 16, y + 238, muted);
        }
    }
    panel(24, 632, 1232, 72);
}

UiTask<void> showBattleEffectsPreview(UiFlow& ui)
{
    auto content = ChessApplicationSessionHost::instance().contentFor(Difficulty::Normal);
    ScenePreloader::LoadQueue loads;
    for (int id = 221; id <= 228; ++id) loads.addTextureGroup("原創彈道", std::format("eft/eft{:03}", id));
    co_await ScenePreloader::showPromptAndPreload(ui, "正在載入特效預覽…", std::move(loads));
    BattleEffectsPreview view(*content);
    co_await ui.run(view, view.playback(ui));
}
