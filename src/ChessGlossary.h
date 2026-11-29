#pragma once

#include <array>
#include <cstddef>
#include <string_view>
#include <vector>

namespace KysChess
{
enum class ChessTerm
{
    DamageReturn, ProjectileCounter, BlockCounter, SkillDamage, GuaranteedHit, PureDamage,
    Shield, StatusShield, StaggerShield, Lifesteal, Pierce, ClearProjectile, Execute, LowHpDamage,
    Count
};

struct ChessTermDefinition
{
    std::string_view label;
    std::string_view description;
    std::string_view alternate{};
};

inline constexpr std::array chessGlossary{
    ChessTermDefinition{"武功傷害返還", "受到武功命中時，依本次計算出的武功傷害，按比例直接對攻擊者造成傷害。"},
    ChessTermDefinition{"彈道回擊", "受到符合條件的遠程彈道命中時，向攻擊者發出回擊彈道。來襲彈道的這次命中照常結算，回擊彈道命中後才造成傷害。", "回擊彈道"},
    ChessTermDefinition{"格擋反擊", "受到可格擋的攻擊時，有機率格擋這次攻擊，並嘗試施放自己的絕招。", "格擋並嘗試施放絕招反擊"},
    ChessTermDefinition{"武功傷害", "帶有武功的普攻與絕招命中時造成的傷害。"},
    ChessTermDefinition{"必中", "武功命中時略過閃避及格擋判定。無敵與護盾仍可保護目標。"},
    ChessTermDefinition{"純粹傷害", "略過固定防禦扣減。百分比減傷與護盾仍可影響最後損失的生命。"},
    ChessTermDefinition{"護盾", "先用護盾值吸收傷害，剩餘的傷害才由生命承受。"},
    ChessTermDefinition{"狀態護盾", "消耗護盾值來縮短或抵擋負面狀態。有持續時間的效果，每點護盾抵銷一幀。"},
    ChessTermDefinition{"硬直護盾", "每點護盾抵銷一幀眩暈或受擊硬直。"},
    ChessTermDefinition{"吸血", "依目標實際損失的生命回復自身。遭護盾吸收的部分不計入。"},
    ChessTermDefinition{"貫穿", "攻擊命中後可繼續穿過敵人，並可命中後方的目標。"},
    ChessTermDefinition{"清除彈道", "移除清除範圍內符合條件的敵方彈道。清除範圍與可清除的彈道由各招式決定。", "清除敵方彈道"},
    ChessTermDefinition{"處決", "這次命中的預計傷害若會使目標生命低於效果門檻，可直接扣盡其剩餘生命。"},
    ChessTermDefinition{"低血追加傷害", "目標符合生命門檻時，按其最大生命的一定比例追加傷害。"},
};
static_assert(chessGlossary.size() == static_cast<std::size_t>(ChessTerm::Count));

inline const ChessTermDefinition& chessTermDefinition(ChessTerm term)
{
    return chessGlossary[static_cast<std::size_t>(term)];
}

struct ChessTermSpan
{
    ChessTerm term{};
    std::size_t start{};
    std::size_t end{};
};

// 只用於玩法效果描述。同一位置優先完整詞條，例如「狀態護盾」。
inline std::vector<ChessTermSpan> chessEffectTerms(std::string_view text)
{
    std::vector<ChessTermSpan> terms;
    for (std::size_t cursor = 0; cursor < text.size();)
    {
        ChessTermSpan next{ .start = text.size(), .end = text.size() };
        for (std::size_t index = 0; index < chessGlossary.size(); ++index)
        {
            const auto& entry = chessGlossary[index];
            for (const auto name : {entry.label, entry.alternate})
            {
                if (name.empty()) continue;
                auto start = text.find(name, cursor);
                while (static_cast<ChessTerm>(index) == ChessTerm::Execute && start < text.size()
                    && text.substr(start).starts_with("處決傷害"))
                    start = text.find(name, start + name.size());
                if (start < next.start || (start == next.start && start < text.size() &&
                        name.size() > next.end - next.start))
                    next = {static_cast<ChessTerm>(index), start, start + name.size()};
            }
        }
        if (next.start == text.size()) break;
        terms.push_back(next);
        cursor = next.end;
    }
    return terms;
}
}
