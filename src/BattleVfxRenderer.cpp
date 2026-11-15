#include "BattleVfxRenderer.h"
#include "Engine.h"

#include <array>
#include <cmath>

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor, float scale,
    float angle, float lengthScale, float alpha)
{
    // 每段使用透明羽化邊的彩色四邊形，一次提交，避免大量單像素線與貼圖資源。
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(geometry.size() * 8);
    indices.reserve(geometry.size() * 18);
    const auto project = [&](Pointf p)
    {
        p.x *= lengthScale;
        return anchor + Pointf{(p.x * std::cos(angle) - p.y * std::sin(angle)) * scale,
            (p.x * std::sin(angle) + p.y * std::cos(angle)) * scale};
    };
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        auto normal = Pointf{from.y - to.y, to.x - from.x};
        if (normal.norm() < 0.001f) continue;
        normal.normTo(1);
        const float half = stroke.width * scale * .5f;
        const std::array offsets{-half - 1.4f, -half, half, half + 1.4f};
        const int base = static_cast<int>(vertices.size());
        for (int i = 0; i < 4; ++i)
        {
            const auto a = from + normal * offsets[i], b = to + normal * offsets[i];
            const SDL_FColor color{stroke.color.r / 255.0f, stroke.color.g / 255.0f,
                stroke.color.b / 255.0f, i == 0 || i == 3 ? 0.0f : stroke.color.a / 255.0f * alpha};
            vertices.push_back({{a.x, a.y}, color, {}});
            vertices.push_back({{b.x, b.y}, color, {}});
        }
        for (int i = 0; i < 3; ++i)
        {
            const int a = base + i * 2;
            indices.insert(indices.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
        }
    }
    Engine::getInstance()->renderColoredMesh(vertices, indices);
}
