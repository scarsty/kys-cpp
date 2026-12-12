#include "ChessProgressionScreen.h"

#include "ChessGlossaryUi.h"
#include "ChessPresentationHelpers.h"
#include "ChessProgressionRules.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "Font.h"
#include "PointerInput.h"
#include "UIRenderer.h"
#include "UiControls.h"
#include "UiGeometry.h"
#include "UiRegion.h"

#include <algorithm>
#include <format>
#include <vector>

namespace KysChess
{
namespace
{

using namespace ChessUiStyle;

void fillRect(UiRect frame, Color color, int radius = 0)
{
    UIRenderer::getInstance()->fillRoundedRect(color, frame.x, frame.y, frame.w, frame.h, radius);
}

void outlineRect(UiRect frame, Color color, int radius = 0)
{
    UIRenderer::getInstance()->drawRoundedRect(color, frame.x, frame.y, frame.w, frame.h, radius);
}

Color themeAccentColor(ChessStageThemeId theme, std::uint8_t alpha = 255)
{
    const auto& info = chessStageThemeInfo(theme);
    return { info.accentR, info.accentG, info.accentB, alpha };
}

Color rewardKindColor(ChessProgressionRewardKind kind)
{
    return progressionRewardTagVisual(kind).tint;
}

class ChessProgressionScreen final : public UiScreen<int>
{
public:
    ChessProgressionScreen(const ChessGameSession& session, int initialNodeId)
        : session_(session)
        , roadmap_(buildChessProgressionRoadmap(session.state(), session.content()))
        , selectedNodeId_(initialNodeId >= 0 && roadmap_.node(initialNodeId) ? initialNodeId : roadmap_.currentNodeId)
    {
        controls_ = addChild<UiFocusGroup>();
        onDismiss(resultAction(0));
        rebuild();
    }

private:
    struct NodeControl final : UiRegion
    {
        ChessProgressionScreen& screen;
        int nodeId{};
        UIRenderer::Drawing drawing;

        NodeControl(ChessProgressionScreen& owner, int id)
            : screen(owner)
            , nodeId(id)
        {
        }

        void draw() override
        {
            const auto* node = screen.roadmap_.node(nodeId);
            if (!node)
            {
                return;
            }
            const auto frame = bounds();
            const auto state = interaction();
            const bool completed = !screen.roadmap_.campaignComplete
                ? node->id < screen.roadmap_.currentNodeId
                : true;
            const bool current = !screen.roadmap_.campaignComplete && node->id == screen.roadmap_.currentNodeId;
            const bool selected = node->id == screen.inspectedNodeId();
            const bool hovered = state.hovered || getState() == NodePress;

            Color bg = quietFill;
            if (selected || hovered)
            {
                bg = activeFill;
            }
            else if (current)
            {
                bg = { 96, 82, 52, 170 };
            }
            else if (node->isMilestone)
            {
                bg = { 56, 44, 34, 170 };
            }
            else if (completed)
            {
                bg = { 28, 34, 28, 130 };
            }
            fillRect(frame, bg, Spacing::controlCorner);

            const Color accent = current ? progressionCurrentIndicatorColor()
                : node->isFinal ? negative
                : node->isMilestone ? gold
                : completed ? positive
                : themeAccentColor(node->theme, 180);
            fillRect({ frame.x + 1, frame.y + 3, 3, frame.h - 6 }, accent);

            if (current)
            {
                attentionOutline(frame, progressionCurrentIndicatorColor(), 3);
            }
            else if (state.focused)
            {
                outlineRect(frame, focusLine, Spacing::controlCorner);
            }
            else if (selected)
            {
                outlineRect(frame, gold, Spacing::controlCorner);
            }
            else if (node->isMilestone)
            {
                outlineRect(frame, { gold.r, gold.g, gold.b, 120 }, Spacing::controlCorner);
            }
            else
            {
                outlineRect(frame, line, Spacing::controlCorner);
            }

            if (selected)
            {
                fillRect({ frame.x + 6, frame.y + frame.h - 3, frame.w - 12, 2 }, gold);
            }

            UIRenderer::getInstance()->draw(drawing);
        }
    };

    struct CloseButton final : UiRegion
    {
        void draw() override
        {
            const auto frame = bounds();
            controlSurface(frame, interaction());
            asset("chess-preparation", iconId(Icon::Close),
                { frame.x + (frame.w - 20) / 2, frame.y + (frame.h - 20) / 2, 20, 20 }, false, ink);
        }
    };

    int inspectedNodeId() const
    {
        return hoveredNodeId_ >= 0 ? hoveredNodeId_ : selectedNodeId_;
    }

    void rebuild()
    {
        controls_->clearChilds();
        nodeControls_.clear();
        nodeFrames_.clear();
        tagBadges_.clear();
        staticContent_ = {};
        inspectorContent_ = {};

        w_ = Engine::getInstance()->getUIWidth();
        h_ = Engine::getInstance()->getUIHeight();

        const UiRect headerRect{ 16, 12, w_ - 32, 56 };
        const UiRect bodyRect{ 16, 76, w_ - 32, h_ - 92 };
        inspectorRect_ = { bodyRect.x + bodyRect.w - 344, bodyRect.y, 344, bodyRect.h };
        graphRect_ = { bodyRect.x, bodyRect.y, bodyRect.w - inspectorRect_.w - 12, bodyRect.h };

        auto* closeBtn = controls_->addChild<CloseButton>();
        closeBtn->setFrame({ headerRect.x + headerRect.w - 48, headerRect.y + 6, 44, 44 });
        closeBtn->onClick(resultAction(0));

        const int actCount = std::max(1, static_cast<int>(roadmap_.acts.size()));
        const UiRect rowsArea = UiGeometry::inset(graphRect_, 12, 10);
        const int rowGap = 6;
        const int rowHeight = std::max(54, (rowsArea.h - rowGap * (actCount - 1)) / actCount);

        nodeFrames_.resize(roadmap_.nodes.size());
        for (int actIdx = 0; actIdx < actCount; ++actIdx)
        {
            const auto& act = roadmap_.acts[static_cast<std::size_t>(actIdx)];
            const UiRect rowRect{
                rowsArea.x,
                rowsArea.y + actIdx * (rowHeight + rowGap),
                rowsArea.w,
                rowHeight,
            };
            const int labelW = 174;
            const UiRect trackRect{
                rowRect.x + labelW + 10,
                rowRect.y + 4,
                rowRect.w - labelW - 16,
                rowRect.h - 8,
            };
            const int count = std::max(1, static_cast<int>(act.nodeIds.size()));
            const int nodeGap = 14;
            const int nodeW = (trackRect.w - nodeGap * (count - 1)) / count;
            for (int col = 0; col < count; ++col)
            {
                const int nodeId = act.nodeIds[static_cast<std::size_t>(col)];
                const auto* node = roadmap_.node(nodeId);
                if (!node)
                {
                    continue;
                }
                // Reserve slight vertical offset for future multi-lane DAG nodes.
                const int laneShift = node->lane * 6;
                const UiRect frame{
                    trackRect.x + col * (nodeW + nodeGap),
                    trackRect.y + laneShift,
                    nodeW,
                    trackRect.h,
                };
                nodeFrames_[static_cast<std::size_t>(nodeId)] = frame;

                auto* ctrl = controls_->addChild<NodeControl>(*this, nodeId);
                ctrl->setFrame(frame);
                ctrl->onClick([this, nodeId]
                {
                    selectedNodeId_ = nodeId;
                    rebuildInspector();
                });
                recordNodeDrawing(*ctrl, *node, frame);
                nodeControls_.push_back(ctrl);
            }
        }

        {
            auto recording = UIRenderer::getInstance()->record(staticContent_);
            fillRect({ 0, 0, w_, h_ }, { 10, 9, 8, 175 });
            fillRect(headerRect, panelFill, Spacing::panelCorner);
            outlineRect(headerRect, line, Spacing::panelCorner);
            fillRect(graphRect_, panelFill, Spacing::panelCorner);
            outlineRect(graphRect_, line, Spacing::panelCorner);
            fillRect(inspectorRect_, panelFill, Spacing::panelCorner);
            outlineRect(inspectorRect_, line, Spacing::panelCorner);

            // Header title and summary.
            Font::getInstance()->draw("江湖賽程圖", Type::pageTitle, headerRect.x + 18, headerRect.y + 15, gold);
            const auto* activeAct = roadmap_.currentAct();
            const std::string progressText = roadmap_.campaignComplete
                ? std::format("已通關 · {}", chessDifficultyDisplayName(session_.content().difficulty()))
                : std::format("第 {}/{} 關 · {} · {}",
                    roadmap_.currentNodeId + 1,
                    static_cast<int>(roadmap_.nodes.size()),
                    chessDifficultyDisplayName(session_.content().difficulty()),
                    activeAct ? activeAct->title : "");
            Font::getInstance()->draw(progressText, Type::metadata, headerRect.x + 156, headerRect.y + 20, ink);

            // Compact restrained icon legend on the right of the header (hoverable for full descriptions).
            struct LegendItem
            {
                const char* label;
                ChessProgressionTagVisual visual;
            };
            const std::array<LegendItem, 5> kLegend{{
                { "裝備", progressionRewardTagVisual(ChessProgressionRewardKind::Equipment) },
                { "內功", progressionRewardTagVisual(ChessProgressionRewardKind::Neigong) },
                { "封禁", progressionRewardTagVisual(ChessProgressionRewardKind::ForcedBan) },
                { "神兵", progressionRewardTagVisual(ChessProgressionRewardKind::DivineWeaponShop) },
                { "敵械", progressionEnemyArmedTagVisual() },
            }};
            int lx = headerRect.x + headerRect.w - 64;
            for (auto it = kLegend.rbegin(); it != kLegend.rend(); ++it)
            {
                const int lw = 16 + 6 + Font::getTextDrawSize(it->label) * 7 + 12;
                lx -= lw + 6;
                const UiRect pill{ lx, headerRect.y + 16, lw, 24 };
                fillRect(pill, { 28, 26, 24, 220 }, 4);
                outlineRect(pill, { 148, 138, 124, 120 }, 4);
                asset("chess-preparation", iconId(it->visual.icon), { pill.x + 5, pill.y + 4, 16, 16 }, false, it->visual.tint);
                Font::getInstance()->draw(it->label, 14, pill.x + 25, pill.y + 5, ink);
                tagBadges_.push_back({
                    .frame = pill,
                    .icon = it->visual.icon,
                    .tint = it->visual.tint,
                    .badgeText = it->label,
                    .legendStyle = true,
                    .infoCard = ChessInfoCardContent{
                        .title = it->visual.title,
                        .description = it->visual.summary,
                        .titleColor = it->visual.tint,
                    },
                });
            }

            // Act labels and DAG connector lines.
            for (int actIdx = 0; actIdx < actCount; ++actIdx)
            {
                const auto& act = roadmap_.acts[static_cast<std::size_t>(actIdx)];
                const UiRect rowRect{
                    rowsArea.x,
                    rowsArea.y + actIdx * (rowHeight + rowGap),
                    rowsArea.w,
                    rowHeight,
                };
                const bool isCurrentAct = !roadmap_.campaignComplete && roadmap_.currentAct()
                    && roadmap_.currentAct()->actIndex == actIdx;
                UIRenderer::getInstance()->pushClip(rowRect);
                asset("chess-stage-strips", static_cast<int>(act.theme), rowRect, false);
                UIRenderer::getInstance()->popClip();
                fillRect(rowRect, isCurrentAct ? Color{ 38, 32, 24, 96 } : Color{ 16, 15, 14, 128 }, 4);
                if (isCurrentAct)
                {
                    outlineRect(rowRect, { gold.r, gold.g, gold.b, 130 }, 4);
                }
                fillRect({ rowRect.x + 2, rowRect.y + 6, 4, rowRect.h - 12 }, themeAccentColor(act.theme), 2);
                label(act.title, 16, rowRect.x + 14, rowRect.y + (rowRect.h > 64 ? 13 : 9),
                    isCurrentAct ? gold : ink, 162);
                label(act.venueName, 14, rowRect.x + 14, rowRect.y + (rowRect.h > 64 ? 36 : 30),
                    themeAccentColor(act.theme), 162);
            }

            // Draw directed connectors for all DAG edges (within-act and cross-act row transitions).
            for (const auto& node : roadmap_.nodes)
            {
                const auto& from = nodeFrames_[static_cast<std::size_t>(node.id)];
                for (const int nextId : node.nextNodeIds)
                {
                    const auto* target = roadmap_.node(nextId);
                    if (!target)
                    {
                        continue;
                    }
                    const auto& to = nodeFrames_[static_cast<std::size_t>(nextId)];
                    const bool traversed = roadmap_.campaignComplete || nextId <= roadmap_.currentNodeId;
                    const Color edgeColor = traversed ? Color{ positive.r, positive.g, positive.b, 170 }
                        : Color{ gold.r, gold.g, gold.b, 95 };
                    if (target->actIndex == node.actIndex)
                    {
                        const int x1 = from.x + from.w;
                        const int y1 = from.y + from.h / 2;
                        const int x2 = to.x;
                        const int y2 = to.y + to.h / 2;
                        const int midX = (x1 + x2) / 2;
                        fillRect({ x1, y1 - 1, std::max(1, midX - x1), 2 }, edgeColor);
                        if (y1 != y2)
                        {
                            fillRect({ midX - 1, std::min(y1, y2), 2, std::abs(y2 - y1) + 2 }, edgeColor);
                        }
                        fillRect({ midX, y2 - 1, std::max(1, x2 - midX), 2 }, edgeColor);
                    }
                    else
                    {
                        // Subtle stepped wrap-around connector bridging Act N's last node to Act N+1's first node.
                        const int startX = from.x + from.w;
                        const int startY = from.y + from.h / 2;
                        const int railX = std::min(graphRect_.x + graphRect_.w - 6, startX + 8);
                        const int gutterY = (from.y + from.h + to.y) / 2;
                        const int entryX = to.x - 6;
                        const int endY = to.y + to.h / 2;
                        const Color crossColor = traversed ? Color{ positive.r, positive.g, positive.b, 130 }
                            : Color{ gold.r, gold.g, gold.b, 75 };
                        fillRect({ startX, startY - 1, std::max(1, railX - startX), 2 }, crossColor);
                        fillRect({ railX - 1, startY, 2, std::max(1, gutterY - startY + 1) }, crossColor);
                        fillRect({ entryX, gutterY - 1, std::max(1, railX - entryX), 2 }, crossColor);
                        fillRect({ entryX, gutterY, 2, std::max(1, endY - gutterY + 1) }, crossColor);
                        fillRect({ entryX, endY - 1, std::max(1, to.x - entryX), 2 }, crossColor);
                    }
                }
            }
        }

        rebuildInspector();
        controls_->focus();
        if (selectedNodeId_ >= 0 && selectedNodeId_ < static_cast<int>(nodeControls_.size()))
        {
            nodeControls_[static_cast<std::size_t>(selectedNodeId_)]->focus();
        }
    }

    void recordNodeDrawing(NodeControl& ctrl, const ChessProgressionNode& node, UiRect frame)
    {
        auto recording = UIRenderer::getInstance()->record(ctrl.drawing);
        const bool completed = roadmap_.campaignComplete || node.id < roadmap_.currentNodeId;
        const bool current = !roadmap_.campaignComplete && node.id == roadmap_.currentNodeId;

        const Color titleColor = current ? gold : completed ? positive : ink;
        const std::string title = std::format("第 {} 關", node.fightNumber);
        Font::getInstance()->draw(title, 16, frame.x + 10, frame.y + 6, titleColor);

        // Status / milestone pill at top-right.
        std::string badge;
        Color badgeColor = muted;
        if (current)
        {
            badge = "目前";
            badgeColor = gold;
        }
        else if (node.isFinal)
        {
            badge = "決戰";
            badgeColor = negative;
        }
        else if (node.isMilestone)
        {
            badge = "關隘";
            badgeColor = gold;
        }
        else if (completed)
        {
            badge = "已破";
            badgeColor = positive;
        }
        if (!badge.empty())
        {
            const int bw = Font::getTextDrawSize(badge) * 7 + 8;
            const int bx = frame.x + frame.w - bw - 6;
            fillRect({ bx, frame.y + 5, bw, 18 }, { 20, 18, 16, 200 }, 3);
            Font::getInstance()->draw(badge, 13, bx + 4, frame.y + 7, badgeColor);
        }

        // Bottom row: restrained icon badges with per-icon hover tooltips.
        constexpr Color tagBg{ 26, 24, 22, 215 };
        constexpr Color tagBorder{ 148, 138, 124, 125 };
        int px = frame.x + 10;
        const int py = frame.y + frame.h - 25;
        const int maxX = frame.x + frame.w - 6;
        auto drawIconBadge = [&](const ChessProgressionTagVisual& vis, const std::string& countText, const std::string& detailText)
        {
            const int iconSz = 16;
            const int countW = countText.empty() ? 0 : displayTextAdvance(countText, 12) + 2;
            const int pw = iconSz + 6 + countW;
            if (px + pw > maxX)
            {
                return;
            }
            const UiRect badge{ px, py, pw, 22 };
            fillRect(badge, tagBg, 3);
            outlineRect(badge, tagBorder, 3);
            asset("chess-preparation", iconId(vis.icon), { badge.x + 3, badge.y + 3, iconSz, iconSz }, false, vis.tint);
            if (!countText.empty())
            {
                Font::getInstance()->draw(countText, 12, badge.x + 3 + iconSz + 1, badge.y + 5, vis.tint);
            }
            tagBadges_.push_back({
                .frame = badge,
                .icon = vis.icon,
                .tint = vis.tint,
                .badgeText = countText,
                .legendStyle = false,
                .infoCard = ChessInfoCardContent{
                    .title = vis.title,
                    .description = detailText.empty() ? std::string(vis.summary) : detailText,
                    .titleColor = vis.tint,
                },
            });
            px += pw + 4;
        };

        for (const auto& reward : node.rewards)
        {
            drawIconBadge(progressionRewardTagVisual(reward.kind), {}, reward.detail);
        }
        if (node.enemyEquipmentCount > 0)
        {
            drawIconBadge(progressionEnemyArmedTagVisual(), std::to_string(node.enemyEquipmentCount),
                std::format("敵方 {} 名棋子持械出戰（最高 {} 階{}）",
                    node.enemyEquipmentCount, node.enemyEquipmentMaxTier,
                    node.enemyDualEquipment ? " · 雙裝備" : ""));
        }
        else if (node.noEnemySynergy)
        {
            const int pw = Font::getTextDrawSize("無羈絆") * 6 + 8;
            if (px + pw <= maxX)
            {
                fillRect({ px, py + 2, pw, 18 }, tagBg, 3);
                outlineRect({ px, py + 2, pw, 18 }, { 120, 114, 106, 110 }, 3);
                Font::getInstance()->draw("無羈絆", 12, px + 4, py + 5, muted);
            }
        }
        else if (node.rewards.empty())
        {
            Font::getInstance()->draw(std::format("{}敵 · +{}金", node.enemyCount, node.baseGold),
                13, px, py + 4, muted);
        }
    }

    void rebuildInspector()
    {
        inspectorContent_ = {};
        renderedInspectorNodeId_ = inspectedNodeId();
        const auto* node = roadmap_.node(renderedInspectorNodeId_);
        if (!node)
        {
            return;
        }
        const auto& theme = chessStageThemeInfo(node->theme);
        const auto& act = roadmap_.acts[static_cast<std::size_t>(node->actIndex)];
        const bool completed = roadmap_.campaignComplete || node->id < roadmap_.currentNodeId;
        const bool current = !roadmap_.campaignComplete && node->id == roadmap_.currentNodeId;

        auto recording = UIRenderer::getInstance()->record(inspectorContent_);
        const int x = inspectorRect_.x + 18;
        const int innerW = inspectorRect_.w - 36;
        int y = inspectorRect_.y + 18;

        // Node heading.
        const std::string heading = node->isFinal
            ? std::format("第 {} 關 · 終局決戰", node->fightNumber)
            : node->isMilestone
                ? std::format("第 {} 關 · 關隘試煉", node->fightNumber)
                : std::format("第 {} 關", node->fightNumber);
        Font::getInstance()->draw(heading, Type::sectionTitle, x, y,
            node->isFinal ? negative : node->isMilestone ? gold : ink);
        y += 30;

        const std::string statusLine = current ? "狀態：目前挑戰關卡"
            : completed ? "狀態：已通關"
            : std::format("狀態：尚餘 {} 場到達", node->id - roadmap_.currentNodeId);
        Font::getInstance()->draw(statusLine, Type::metadata, x, y, current ? gold : completed ? positive : muted);
        y += 28;

        // Venue / Act card with painted stage strip backdrop.
        const UiRect venueCard{ x, y, innerW, 84 };
        UIRenderer::getInstance()->pushClip(venueCard);
        asset("chess-stage-strips", static_cast<int>(node->theme), venueCard, false);
        UIRenderer::getInstance()->popClip();
        fillRect(venueCard, { 24, 21, 18, 135 }, 4);
        outlineRect(venueCard, { theme.accentR, theme.accentG, theme.accentB, 110 }, 4);
        fillRect({ venueCard.x + 2, venueCard.y + 6, 4, venueCard.h - 12 }, themeAccentColor(node->theme), 2);
        label(act.title, 16, venueCard.x + 14, venueCard.y + 10, themeAccentColor(node->theme), innerW - 22);
        label(std::format("場景：{}", theme.venueName), 15, venueCard.x + 14, venueCard.y + 34, ink, innerW - 22);
        label(std::string(theme.summary), 14, venueCard.x + 14, venueCard.y + 56, muted, innerW - 22);
        y += venueCard.h + 16;

        // Enemy preview section.
        Font::getInstance()->draw("敵軍預告", Type::body, x, y, gold);
        y += 26;
        fillRect({ x, y, innerW, 1 }, line);
        y += 10;

        Font::getInstance()->draw(std::format("敵方人數：{} 名", node->enemyCount), 16, x, y, ink);
        y += 24;
        if (node->enemyCount > 0)
        {
            const std::string starText = node->enemyMinStar == node->enemyMaxStar
                ? std::format("{}★", node->enemyMinStar)
                : std::format("{}★ – {}★", node->enemyMinStar, node->enemyMaxStar);
            const std::string tierText = node->enemyMinTier == node->enemyMaxTier
                ? std::format("{}費", node->enemyMinTier)
                : std::format("{}–{}費", node->enemyMinTier, node->enemyMaxTier);
            Font::getInstance()->draw(std::format("星級 / 費用：{}  ·  {}", starText, tierText), 16, x, y, ink);
            y += 24;
        }
        if (node->noEnemySynergy)
        {
            const bool isEasy = session_.content().difficulty() == Difficulty::Easy;
            Font::getInstance()->draw(
                isEasy ? "敵方陣容：獨立抽角（開局緩衝）" : "敵方陣容：優先低羈絆（開局緩衝）",
                15, x, y, positive);
            y += 24;
        }
        if (node->enemyEquipmentCount > 0)
        {
            const std::string equipWarning = std::format("敵方持械：{} 名敵人（最高 {} 階{}）",
                node->enemyEquipmentCount,
                node->enemyEquipmentMaxTier,
                node->enemyDualEquipment ? " · 雙裝備" : "");
            Font::getInstance()->draw(equipWarning, 15, x, y, negative);
            y += 24;
        }
        else
        {
            Font::getInstance()->draw("敵方裝備：無", 15, x, y, muted);
            y += 24;
        }

        y += 10;
        // Victory rewards section.
        Font::getInstance()->draw("通關收益與事件", Type::body, x, y, gold);
        y += 26;
        fillRect({ x, y, innerW, 1 }, line);
        y += 10;

        const std::string goldText = node->isMilestone
            ? std::format("基礎賞金：+{} 金（含關隘加成）", node->baseGold)
            : std::format("基礎賞金：+{} 金", node->baseGold);
        Font::getInstance()->draw(goldText, 16, x, y, gold);
        y += 24;
        if (current)
        {
            const int interest = ChessProgressionRules::interestGold(session_.state(), session_.content());
            Font::getInstance()->draw(std::format("目前預估利息：+{} 金（合計 +{} 金）",
                interest, node->baseGold + interest), 15, x, y, context);
            y += 24;
        }
        Font::getInstance()->draw(std::format("戰鬥經驗：+{} 經驗", node->experience), 16, x, y, positive);
        y += 28;

        if (node->rewards.empty())
        {
            Font::getInstance()->draw("無額外階段獎勵", 15, x, y, muted);
            y += 24;
        }
        else
        {
            for (const auto& reward : node->rewards)
            {
                const Color c = rewardKindColor(reward.kind);
                fillRect({ x, y + 3, 4, 16 }, c, 2);
                label(reward.detail, 15, x + 12, y + 1, ink, innerW - 12, 2);
                y += 30;
            }
        }

        // Footer route topology hint (prepares UI for future Hard branching).
        const int footerY = inspectorRect_.y + inspectorRect_.h - 58;
        fillRect({ x, footerY, innerW, 1 }, line);
        if (node->nextNodeIds.empty())
        {
            Font::getInstance()->draw("終局關卡 · 通關後可繼續挑戰遠征", 14, x, footerY + 12, gold);
        }
        else if (node->nextNodeIds.size() == 1)
        {
            Font::getInstance()->draw(std::format("下一關：第 {} 關", node->nextNodeIds.front() + 1),
                14, x, footerY + 12, muted);
        }
        else
        {
            Font::getInstance()->draw(std::format("分岔路線：{} 條可選路徑", node->nextNodeIds.size()),
                14, x, footerY + 12, context);
        }
        Font::getInstance()->draw("點擊或移動游標查看各關詳情 · Esc 返回整備", 13, x, footerY + 34, muted);
    }

    void draw() override
    {
        const auto pointer = PointerInput::instance().logicalPointerUiPosition();
        const bool pointerMoved = !hasLastPointer_ || pointer.x != lastPointer_.x || pointer.y != lastPointer_.y;
        lastPointer_ = pointer;
        hasLastPointer_ = true;

        int nextHovered = hoveredNodeId_;
        if (pointerMoved)
        {
            nextHovered = -1;
            for (const auto* ctrl : nodeControls_)
            {
                if (ctrl->interaction().hovered)
                {
                    nextHovered = ctrl->nodeId;
                    break;
                }
            }
        }
        for (const auto* ctrl : nodeControls_)
        {
            if (ctrl->interaction().focused && selectedNodeId_ != ctrl->nodeId)
            {
                selectedNodeId_ = ctrl->nodeId;
                // Keyboard/gamepad focus takes priority over a stationary pointer.
                nextHovered = -1;
            }
        }
        hoveredNodeId_ = nextHovered;
        const int targetInspected = inspectedNodeId();
        if (targetInspected != renderedInspectorNodeId_)
        {
            rebuildInspector();
        }
        UIRenderer::getInstance()->draw(staticContent_);
        UIRenderer::getInstance()->draw(inspectorContent_);
    }

    void drawTopmostOverlay() override
    {
        if (!isInputOwner()) return;
        auto& pointer = PointerInput::instance();
        if (!pointer.hasMouseHover()) return;
        const auto pos = pointer.logicalPointerUiPosition();
        for (const auto& tag : tagBadges_)
        {
            if (!tag.frame.contains(pos)) continue;
            const int radius = tag.legendStyle ? 4 : 3;
            fillRect(tag.frame, activeFill, radius);
            outlineRect(tag.frame, gold, radius);
            if (tag.legendStyle)
            {
                asset("chess-preparation", iconId(tag.icon), { tag.frame.x + 5, tag.frame.y + 4, 16, 16 }, false, gold);
                Font::getInstance()->draw(tag.badgeText, 14, tag.frame.x + 25, tag.frame.y + 5, gold);
            }
            else
            {
                asset("chess-preparation", iconId(tag.icon), { tag.frame.x + 3, tag.frame.y + 3, 16, 16 }, false, gold);
                if (!tag.badgeText.empty())
                {
                    Font::getInstance()->draw(tag.badgeText, 12, tag.frame.x + 20, tag.frame.y + 5, gold);
                }
            }
            drawChessInfoPreview(tag.infoCard, tag.frame);
            return;
        }
    }

    struct TagBadge
    {
        UiRect frame;
        Icon icon;
        Color tint;
        std::string badgeText;
        bool legendStyle{};
        ChessInfoCardContent infoCard;
    };

    const ChessGameSession& session_;
    ChessProgressionRoadmap roadmap_;
    UiFocusGroup* controls_{};
    std::vector<NodeControl*> nodeControls_;
    std::vector<UiRect> nodeFrames_;
    std::vector<TagBadge> tagBadges_;
    UiRect graphRect_{};
    UiRect inspectorRect_{};
    UIRenderer::Drawing staticContent_;
    UIRenderer::Drawing inspectorContent_;
    int selectedNodeId_{};
    int hoveredNodeId_ = -1;
    int renderedInspectorNodeId_ = -1;
    UiPoint lastPointer_{};
    bool hasLastPointer_{};
};

}    // namespace

UiTask<void> showChessProgressionScreen(
    UiFlow& ui,
    const ChessGameSession& session,
    int initialNodeId)
{
    ChessProgressionScreen screen(session, initialNodeId);
    co_await ui.run(screen);
}

}    // namespace KysChess
