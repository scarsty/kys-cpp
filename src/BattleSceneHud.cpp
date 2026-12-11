#include "BattleSceneHud.h"

#include "BattleSceneControls.h"
#include "BattleScenePauseControl.h"
#include "ChessBattleTerms.h"
#include "ChessUiStyle.h"
#include "Font.h"
#include "PointerInput.h"
#include "UIRenderer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <format>
#include <ranges>
#include <string>

namespace
{
constexpr int ROLE_STATUS_BAR_WIDTH = 48;
constexpr int ROLE_STATUS_BAR_HEIGHT = 6;
constexpr int ROLE_STATUS_BAR_Y = -120;
constexpr int ROLE_STATUS_BAR_MP_Y = ROLE_STATUS_BAR_Y + 8;
constexpr int ROLE_STATUS_BAR_FROZEN_Y = ROLE_STATUS_BAR_Y + 16;

struct RuntimeFrozenStatus
{
    int frames{};
    int maxFrames{};
};

RuntimeFrozenStatus runtimeFrozenStatusForUnit(
    const KysChess::Battle::BattleRuntimeSession* session,
    int unitId)
{
    if (session == nullptr)
    {
        return {};
    }
    const auto& record = session->runtime().units.require(unitId);
    return {
        record.status.effects.remainingFrames(KysChess::BattleStatusKind::Stun),
        record.status.effects.maximumFrames(KysChess::BattleStatusKind::Stun),
    };
}
}    // namespace

namespace BattleSceneHud
{
void collectRoleStatusBars(
    const KysChess::Battle::BattleRuntimeUnit& unit,
    double x,
    double statusBarY,
    const KysChess::Battle::BattleRuntimeSession* session,
    std::vector<Engine::SquareTextureDraw>& draws)
{
    if (!unit.alive && unit.feignedDeathFrames == 0)
    {
        return;
    }

    Color outline_color = { 0, 0, 0, 128 };
    const int barLeft = int(std::round(x - ROLE_STATUS_BAR_WIDTH / 2.0));
    const int hpBarY = static_cast<int>(std::round(statusBarY));
    const int mpBarY = hpBarY + (ROLE_STATUS_BAR_MP_Y - ROLE_STATUS_BAR_Y);
    const int extraBarY = hpBarY + (ROLE_STATUS_BAR_FROZEN_Y - ROLE_STATUS_BAR_Y);

    const auto addRectangle = [&](Rect rect, Color color, std::uint8_t alpha)
    {
        if (rect.w <= 0) return;
        color.a = alpha;
        draws.push_back({rect, color});
    };
    const auto addOutline = [&](int bar_x, int bar_y, int width, int height, Color color, std::uint8_t alpha)
    {
        addRectangle({bar_x - 1, bar_y - 1, width + 2, 1}, color, alpha);
        addRectangle({bar_x - 1, bar_y + height, width + 2, 1}, color, alpha);
        addRectangle({bar_x - 1, bar_y, 1, height}, color, alpha);
        addRectangle({bar_x + width, bar_y, 1, height}, color, alpha);
    };

    auto renderBar = [&](int bar_y, int cur, int max, Color background_color, Color shadow_color,
        int height = ROLE_STATUS_BAR_HEIGHT, std::uint8_t fillAlpha = 192)
    {
        if (max <= 0)
        {
            return;
        }

        const double fraction = std::clamp(static_cast<double>(cur) / max, 0.0, 1.0);
        addRectangle({barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, height}, shadow_color, 128);
        addRectangle({barLeft, bar_y, int(fraction * ROLE_STATUS_BAR_WIDTH), height}, background_color, fillAlpha);
        if (height > 2) addOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, height, outline_color, 128);
    };

    if (unit.feignedDeathFrames > 0)
    {
        assert(session);
        const auto& recovery = session->runtime().units.require(unit.id).damage.feignedDeath;
        assert(recovery && recovery->config.delayFrames > 0);
        renderBar(extraBarY, unit.feignedDeathFrames, recovery->config.delayFrames,
            KysChess::ChessUiStyle::ink, KysChess::ChessUiStyle::panelFill);
        return;
    }

    Color background_color = KysChess::ChessUiStyle::allyHealth;
    Color shadow_color = KysChess::ChessUiStyle::panelFill;
    if (unit.team == 1)
    {
        background_color = KysChess::ChessUiStyle::enemyHealth;
    }

    if (session && unit.vitals.hp > 0)
    {
        const auto& effects = session->runtime().effectRules;
        for (const auto& bound : effects.rules())
        {
            if (bound.binding.ownerUnitId != unit.id
                || bound.rule().observation != KysChess::EffectObservationScope::ComboMemberEventSource)
                continue;
            const int count = effects.runtime(bound.binding, bound.rule().id).eligibleEventCount
                % bound.rule().everyNthEvent;
            if (count == 0) break;
            const int spacing = ROLE_STATUS_BAR_WIDTH / bound.rule().everyNthEvent;
            for (int star = 0; star < bound.rule().everyNthEvent; ++star)
            {
                addRectangle({barLeft + star * spacing, hpBarY - 3, 3, 2},
                    star < count ? Color{255, 225, 130, 255} : Color{75, 75, 90, 255}, 255);
            }
            break;
        }
    }

    renderBar(hpBarY, unit.vitals.hp, unit.vitals.maxHp, background_color, shadow_color,
        ROLE_STATUS_BAR_HEIGHT, 255);

    if (unit.vitals.maxHp > 0 && unit.vitals.hp > 0)
    {
        int bar_y = hpBarY;
        int hpFillWidth = std::clamp(
            static_cast<int>(std::round(ROLE_STATUS_BAR_WIDTH * (static_cast<double>(unit.vitals.hp) / unit.vitals.maxHp))),
            0,
            ROLE_STATUS_BAR_WIDTH);

        if (unit.shield > 0)
        {
            int shieldWidth = std::clamp(
                static_cast<int>(std::round(ROLE_STATUS_BAR_WIDTH * (static_cast<double>(unit.shield) / unit.vitals.maxHp))),
                1,
                ROLE_STATUS_BAR_WIDTH);
            int visibleShieldWidth = std::min(shieldWidth, hpFillWidth);
            // Translucent gold overlay spans the health bar while keeping the underlying team color recognizable.
            addRectangle({barLeft, bar_y, visibleShieldWidth, ROLE_STATUS_BAR_HEIGHT}, {250, 200, 0, 255}, 136);
        }

        const bool hasDamageBlocks = [&]()
        {
            if (!session)
            {
                return false;
            }
            const auto& record = session->runtime().units.require(unit.id);
            return record.damage.dualWieldBlocksRemaining > 0
                || std::ranges::any_of(record.status.effects.statuses, [](const auto& status)
                {
                    return status.kind == KysChess::BattleStatusKind::DamageBlockLayer && status.stacks > 0;
                });
        }();
        const bool hasDamageProtection = unit.invincible > 0 || hasDamageBlocks;
        if (hasDamageProtection)
        {
            Color protectionColor = hasDamageBlocks
                ? Color{ 135, 215, 255, 255 }
                : Color{ 255, 170, 95, 255 };
            addOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, protectionColor, 220);
        }
    }

    renderBar(mpBarY, unit.vitals.mp, unit.vitals.maxMp,
        KysChess::ChessUiStyle::mana, shadow_color, ROLE_STATUS_BAR_HEIGHT, 255);

    // Crowd control takes priority, otherwise show action readiness progress; reuse the shared size and anchor.
    const auto frozen = runtimeFrozenStatusForUnit(session, unit.id);
    if (frozen.frames > 0 && frozen.maxFrames > 0)
    {
        renderBar(extraBarY, frozen.frames, frozen.maxFrames, {200, 220, 255, 255}, shadow_color);
    }
    else if (unit.animation.cooldown > 0 && unit.animation.cooldownMax > 0)
    {
        const int progress = std::clamp(
            unit.animation.cooldownMax - unit.animation.cooldown, 0, unit.animation.cooldownMax);
        renderBar(extraBarY, progress, unit.animation.cooldownMax,
            {255, 210, 140, 255}, shadow_color);
    }
}

void drawBattleClockPanel(int battleFrame, double presentedFps)
{
    using namespace KysChess::ChessUiStyle;
    const std::string timeText = KysChess::BattleTerms::formatBattleSecondsFixed2(battleFrame);
    const std::string frameText = KysChess::BattleTerms::formatBattleFrames(battleFrame);
    std::string fpsText;
    std::format_to(std::back_inserter(fpsText), "{:.0f} FPS", presentedFps);
    const int timeX = 98;
    const int frameX = std::max(162, timeX + KysChess::displayTextAdvance(timeText, Type::metadata) + 12);
    const int fpsX = std::max(frameX + 64, frameX + KysChess::displayTextAdvance(frameText, Type::metadata) + 12);
    const int panelW = fpsX + KysChess::displayTextAdvance(fpsText, Type::metadata) - Spacing::gutter + 12;
    panel(Spacing::gutter, battleClockTop, panelW, battleClockHeight);
    auto* font = Font::getInstance();
    const int textY = battleClockTop + (battleClockHeight - Type::metadata) / 2;
    font->draw("戰鬥時間", Type::metadata, 26, textY, ink);
    font->draw(timeText, Type::metadata, timeX, textY, ink);
    font->draw(frameText, Type::metadata, frameX, textY, muted);
    font->draw(fpsText, Type::metadata, fpsX, textY, muted);
}

void drawBattleControls(const BattleSceneHudControlState& state)
{
    if (state.isFormationPreview) return;
    int uiW = 0;
    int uiH = 0;
    Engine::getInstance()->getUISize(uiW, uiH);
    const auto layout = makeBattleControlLayout(uiW);
    const std::string speedText(battleSpeedDisplayText(state.playbackSpeed));
    const std::string paperViewText(battlePaperViewDisplayText(state.paperView));
    const std::string cameraModeText(battleCameraModeDisplayText(state.cameraAutoCenter));

    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    using namespace KysChess::ChessUiStyle;
    enum class ControlTier { Primary, Secondary, Destructive };
    const auto drawControl = [&](BattleControlId id, const std::string& caption, Icon symbol,
        bool enabled = true, ControlTier tier = ControlTier::Primary) {
        const auto rect = *layout.rect(id);
        const bool hovered = enabled && layout.hitTest(pointer) == id;
        const Color bg = !hovered ? panelFill : tier == ControlTier::Destructive ? destructiveFill : activeFill;
        UIRenderer::getInstance()->fillRoundedRect(bg, rect.x, rect.y, rect.w, rect.h, 6);
        const auto color = !enabled ? muted
            : tier == ControlTier::Destructive ? negative
            : tier == ControlTier::Secondary ? (hovered ? ink : muted)
            : gold;
        asset("chess-preparation", iconId(symbol), {rect.x + 18, rect.y + 7, 28, 28}, false, color);
        const int textWidth = Font::getTextDrawSize(caption) * 16 / 2;
        label(caption, 16, rect.x + (rect.w - textWidth) / 2, rect.y + 42, color, rect.w - 8);
    };
    drawControl(BattleControlId::Speed, speedText, Icon::Speed);
    drawControl(BattleControlId::PaperView, paperViewText, state.paperView ? Icon::View3D : Icon::View2D, state.canPaperView, ControlTier::Secondary);
    drawControl(BattleControlId::CameraMode, cameraModeText, state.cameraAutoCenter ? Icon::CameraFollow : Icon::CameraFree, true, ControlTier::Secondary);
    drawControl(BattleControlId::Log, "日誌", Icon::List);
    drawControl(BattleControlId::Pause, state.paused ? "繼續" : "暫停", state.paused ? Icon::Play : Icon::Pause, state.canPause || state.paused);
    drawControl(BattleControlId::Surrender, "投降", Icon::Flag, !state.battleEnded, ControlTier::Destructive);
}
}    // namespace BattleSceneHud
