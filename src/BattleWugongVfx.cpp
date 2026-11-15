#include "BattleWugongVfx.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <numbers>

using KysChess::Battle::BattlePresentationColor;

namespace
{
constexpr float Tau = std::numbers::pi_v<float> * 2;
constexpr BattlePresentationColor White{255, 252, 234, 255};

void ribbon(BattleVfxGeometry& out, float length, float amplitude, float phase,
    BattlePresentationColor color, float width, float offset = 0)
{
    Pointf previous{-length, offset};
    for (int i = 1; i <= 28; ++i)
    {
        const float t = i / 28.0f;
        Pointf point{-length * (1 - t), offset * (1 - t)
            + std::sin(t * 5 + phase) * amplitude * std::sin(t * std::numbers::pi_v<float>)};
        BattleVfxShapes::line(out, previous, point, color, width * (0.2f + t * 0.8f), 0.2f + t * 0.8f);
        previous = point;
    }
}
}

namespace BattleVfxShapes
{
void line(BattleVfxGeometry& out, Pointf from, Pointf to, BattlePresentationColor color, float width, float alpha)
{
    color.a = static_cast<uint8_t>(color.a * std::clamp(alpha, 0.0f, 1.0f));
    out.push_back({from, to, color, width});
}

void arc(BattleVfxGeometry& out, Pointf center, float radiusX, float radiusY,
    float start, float sweep, BattlePresentationColor color, float width, float alpha)
{
    constexpr int Segments = 28;
    for (int i = 0; i < Segments; ++i)
    {
        const float a = start + sweep * i / Segments;
        const float b = start + sweep * (i + 1) / Segments;
        line(out, center + Pointf{std::cos(a) * radiusX, std::sin(a) * radiusY},
            center + Pointf{std::cos(b) * radiusX, std::sin(b) * radiusY}, color, width,
            alpha * (0.25f + 0.75f * std::sin((i + 0.5f) / Segments * std::numbers::pi_v<float>)));
    }
}

void spark(BattleVfxGeometry& out, Pointf center, float radius, BattlePresentationColor color, float alpha)
{
    line(out, center + Pointf{-radius, 0}, center + Pointf{radius, 0}, color, 1.8f, alpha);
    line(out, center + Pointf{0, -radius * 0.55f}, center + Pointf{0, radius * 0.55f}, color, 1.4f, alpha);
}
}

BattleVfxProfile battleWugongVfxProfile(int id, int magicType)
{
    using enum BattleVfxFamily;
    switch (id)
    {
    case 17: case 18: case 81: case 116: return {Finger, {255, 222, 152, 255}};
    case 19: return {Finger, {215, 182, 250, 255}};
    case 49: return {Finger, {184, 255, 222, 255}, 1.2f};
    case 5: case 21: return {Frost, {166, 231, 255, 255}};
    case 4: case 11: case 20: return {Claw, {214, 174, 235, 255}};
    case 35: return {Sword, {206, 246, 255, 255}};
    case 38: case 120: return {Sword, {187, 245, 222, 255}};
    case 40: return {Whip, {255, 221, 119, 255}, 1.1f};
    case 45: return {Sword, {218, 213, 200, 255}, 1.3f};
    case 47: case 119: return {Sword, {229, 242, 255, 255}, 1.15f};
    case 63: return {Blade, {255, 128, 113, 255}};
    case 61: case 65: case 66: case 91: case 93: return {Fire, {255, 172, 82, 255}, 1.15f};
    case 3: case 87: case 95: case 113: case 128: case 137: return {Poison, {164, 232, 142, 255}};
    case 69: return {Whip, {164, 232, 142, 255}};
    case 76: return {Whip, {199, 234, 238, 255}};
    case 85: case 88: return {Taiji, {191, 186, 250, 255}};
    case 16: case 46: case 97: case 43: return {Taiji, {201, 226, 255, 255}, 1.1f};
    case 26: case 103: return {Dragon, {255, 214, 126, 255}, 1.2f};
    case 73: case 92: return {Sound, {255, 237, 182, 255}, 1.25f};
    case 78: case 79: return {Whip, id == 78 ? BattlePresentationColor{234, 204, 138, 255}
        : BattlePresentationColor{210, 238, 255, 255}};
    case 75: case 77: case 112: return {Blade, {225, 238, 255, 255}};
    case 86: case 126: return {Staff, {233, 218, 169, 255}};
    case 127: case 133: case 134: case 90: return {Healing, {181, 247, 207, 255}};
    case 72: case 82: case 100: case 94: case 96: case 108: return {Protection, {171, 225, 248, 255}};
    case 22: case 24: return {Palm, {235, 245, 255, 255}, 1.15f};
    default:
        switch (magicType)
        {
        case 1: return {Palm, {255, 225, 178, 255}};
        case 2: return {Sword, {192, 228, 255, 255}};
        case 3: return {Blade, {255, 202, 146, 255}};
        case 4: return {Staff, {220, 210, 250, 255}};
        default: return {Palm, {227, 235, 250, 255}};
        }
    }
}

BattleVfxGeometry battleWugongVfx(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, bool piercing)
{
    using namespace BattleVfxShapes;
    using enum BattleVfxFamily;
    assert(duration > 0 && frame >= 0);
    BattleVfxGeometry out;
    if (frame >= duration) return out;
    out.reserve(220);
    const auto color = profile.color;
    const float t = float(frame) / duration;
    const float flutter = frame * 0.23f;
    if (phase == BattleVfxPhase::Impact || phase == BattleVfxPhase::Cancel)
    {
        const bool cancel = phase == BattleVfxPhase::Cancel;
        const float fade = std::pow(1 - t, 1.7f);
        const float reach = (piercing ? 44.0f : 72.0f) * (0.2f + std::sqrt(t));
        // 初始斜切亮芯落在角色前景，碎光沿飛行方向散開，貫穿不作落地爆圈。
        spark(out, {}, (cancel ? 14 : 30) * (1 - t), White, fade);
        line(out, {-11 * (1 - t), 18 * (1 - t)}, {13 * (1 - t), -24 * (1 - t)}, White, 5, fade);
        for (int i = 0; i < (cancel ? 6 : 10); ++i)
        {
            const float a = i * 2.39996f + (piercing ? -1.2f : 0);
            const float bias = piercing ? 0.7f : 0;
            const Pointf direction{std::cos(a) + bias, std::sin(a) * (piercing ? 0.6f : 1)};
            const auto tip = direction * (reach * (0.55f + (i % 3) * 0.2f));
            line(out, tip * (0.55f + t * 0.3f), tip, color, 2.2f * (1 - t) + 0.5f, fade);
        }
        arc(out, {reach * 0.15f, 0}, reach * 0.7f, reach * 0.55f, -1.3f, 2.6f, color, 2.5f, fade * .8f);
        if (profile.family == Claw)
            for (int i = -1; i <= 1; ++i) line(out, {-18 + i * 8.0f, 25}, {22 + i * 8.0f, -24}, color, 2, fade);
        switch (profile.family)
        {
        case Sword: case Finger:
            line(out, {-30 * (1 - t), 12 * (1 - t)}, {38 * (1 - t), -16 * (1 - t)}, White, 3, fade);
            break;
        case Blade:
            arc(out, {-reach * .2f, 0}, reach * .8f, reach * .6f, -1.4f, 2.8f, White, 3, fade);
            break;
        case Palm: case Staff: case Dragon:
            arc(out, {}, reach * .55f, reach * .75f, -1.3f, 2.6f, color, 4, fade);
            line(out, {-reach * .3f, 0}, {reach * .7f, 0}, White, 3, fade);
            break;
        case Whip:
            ribbon(out, reach, 20 * (1 - t), t * 5, color, 2.8f);
            break;
        case Sound: case Taiji:
            for (int i = 0; i < 2; ++i) arc(out, {}, reach * (.5f + i * .3f), reach * (.5f + i * .3f),
                t * 4 + i * 2, 3.2f, color, 2, fade * .75f);
            break;
        case Fire:
            for (int i = 0; i < 5; ++i) line(out, {-20 + i * 10.0f, 8 - t * 15},
                {-24 + i * 12.0f + std::sin(i + t * 6) * 8, -reach * (.4f + i % 2 * .3f)}, color, 3, fade);
            break;
        case Frost:
            for (int i = 0; i < 6; ++i)
            {
                const float a = i * Tau / 6;
                const Pointf v{std::cos(a), std::sin(a)};
                line(out, v * (reach * .4f), v * reach, color, 2.6f, fade);
                line(out, v * (reach * .75f), v * (reach * .6f) + Pointf{-v.y * 8, v.x * 8}, color, 1.4f, fade);
            }
            break;
        case Poison:
            for (int i = 0; i < 4; ++i) arc(out, {reach * (.15f + i * .12f), (i % 2 ? 1 : -1) * reach * .25f},
                4 + t * 6, 7 + t * 7, 0, 5, color, 2, fade * .7f);
            break;
        case Healing: case Protection: case Claw: break;
        }
    }
    else if (phase == BattleVfxPhase::Cast)
    {
        const float fade = (1 - t) * (1 - t);
        spark(out, {}, 14 + std::sin(t * std::numbers::pi_v<float>) * 10, White, fade);
        arc(out, {-4, 0}, 12 + t * 22, 8 + t * 16, -1.2f, 2.4f, color, 2, fade);
        ribbon(out, 30, 8, flutter, color, 2);
    }
    else
    {
        // 速度、追蹤、反彈與螺旋仍取自真實彈道；這裡只生成朝向右方的局部輪廓。
        switch (profile.family)
        {
        case Sword:
        case Finger:
            ribbon(out, 120, 4, flutter, color, 9);
            ribbon(out, 120, 4, flutter, White, 2.6f);
            ribbon(out, 108, 10, flutter + 2, color, 1.5f, -7);
            line(out, {-40, 0}, {3, 0}, White, 3);
            break;
        case Blade:
        case Claw:
            for (int i = 0; i < (profile.family == Claw ? 3 : 2); ++i)
            {
                const float offset = (i - 1) * 13.0f;
                arc(out, {-28 - i * 9.0f, offset}, 34, 46 - i * 5.0f, -1.18f, 2.36f, color, 8 - i * 2.0f, .5f);
                arc(out, {-28 - i * 9.0f, offset}, 34, 46 - i * 5.0f, -1.18f, 2.36f, White, 2.4f);
            }
            ribbon(out, 95, 6, flutter, color, 1.5f);
            break;
        case Staff:
            ribbon(out, 112, 3, flutter, color, 9);
            ribbon(out, 112, 3, flutter, White, 3);
            arc(out, {-15, 0}, 19, 27, -1.2f, 2.4f, color, 2.5f);
            break;
        case Whip:
            for (int i = 0; i < 3; ++i) ribbon(out, 146 - i * 12.0f, 13 - i * 3.0f, flutter + i * .8f, i ? color : White, i ? 1.4f : 3.2f);
            spark(out, {}, 8, White);
            break;
        case Dragon:
            ribbon(out, 146, 18, flutter, color, 16);
            ribbon(out, 146, 18, flutter, White, 3.5f);
            line(out, {-18, -4}, {0, 0}, White, 4);
            line(out, {-18, 4}, {0, 0}, White, 4);
            line(out, {-17, -8}, {-35, -27}, color, 2);
            line(out, {-17, 8}, {-35, 27}, color, 2);
            for (int i = 0; i < 3; ++i) arc(out, {-40 - i * 28.0f, std::sin(flutter + i) * 12}, 13, 18, -1.6f, 2.3f, color, 2);
            break;
        case Taiji:
            arc(out, {-25, 0}, 27, 27, flutter, 2.5f, White, 3.5f);
            arc(out, {-25, 0}, 27, 27, flutter + std::numbers::pi_v<float>, 2.5f, color, 3.5f);
            arc(out, {-25, -12}, 12, 12, 0, std::numbers::pi_v<float>, color, 2);
            arc(out, {-25, 12}, 12, 12, std::numbers::pi_v<float>, std::numbers::pi_v<float>, White, 2);
            ribbon(out, 90, 7, flutter, color, 1.8f);
            break;
        case Sound:
            for (int i = 0; i < 3; ++i) arc(out, {-25 - i * 26.0f, 0}, 22, 24 + i * 13.0f, -1.15f, 2.3f, color, 3 - i * .6f, 1 - i * .2f);
            break;
        case Fire:
        case Frost:
        case Poison:
            for (int i = 0; i < 4; ++i) ribbon(out, 98 - i * 8.0f, 10 + i * 3.0f, flutter + i * 1.6f, i ? color : White, i ? 2 : 5, (i - 1.5f) * 8);
            spark(out, {}, 10, White);
            if (profile.family == Frost)
                for (int i = 0; i < 3; ++i) line(out, {-30 - i * 22.0f, -13}, {-18 - i * 22.0f, 13}, color, 1.3f);
            break;
        case Healing:
        case Protection:
            arc(out, {-14, 0}, 18, 26, flutter, Tau * .8f, color, 3);
            spark(out, {-14, 0}, 10, White, .8f);
            ribbon(out, 70, 10, flutter, color, 1.5f);
            break;
        case Palm:
            for (int i = 0; i < 3; ++i) arc(out, {-23 - i * 16.0f, 0}, 24, 32 - i * 5.0f, -1.15f, 2.3f,
                i ? color : White, i ? 2.4f : 4.5f, 1 - i * .25f);
            ribbon(out, 85, 6, flutter, color, 2);
            break;
        }
    }
    for (auto& stroke : out)
    {
        stroke.from *= profile.size;
        stroke.to *= profile.size;
        stroke.width *= profile.size;
    }
    return out;
}
