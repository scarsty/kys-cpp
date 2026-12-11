#include "ChessPreparationScreen.h"
#include "ChessGuiBattleFlow.h"
#include "ChessGuiSessionAdapter.h"
#include "UIRenderer.h"
#include "UiFlow.h"

#include "ChessCharacterUi.h"
#include "ChessGameQueries.h"
#include "ChessMenuFormatting.h"
#include "ChessPresentationHelpers.h"
#include "ChessProgressionPlan.h"
#include "ChessProgressionScreen.h"
#include "ChessTalentUi.h"
#include "ChessUiStyle.h"
#include "GameUtil.h"
#include "Save.h"
#include "SystemSettings.h"
#include "TextureManager.h"
#include "UiGeometry.h"
#include "UiScrollArea.h"

#include <cmath>
#include <array>
#include <format>
#include <limits>
#include <utility>

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;
constexpr Color equipmentContext = context;

// Engine UI is fixed at 1280x720; the shared presentation layer scales canvas and touch coordinates.
void fill(UiRect frame, Color color, int radius = 0)
{
    UIRenderer::getInstance()->fillRoundedRect(color, frame.x, frame.y, frame.w, frame.h, radius);
}

void outline(UiRect frame, Color color, int radius)
{
    UIRenderer::getInstance()->drawRoundedRect(color, frame.x, frame.y, frame.w, frame.h, radius);
}

ChessAction simpleAction(ChessActionType type)
{
    ChessAction action;
    action.type = type;
    return action;
}

std::vector<PanelTextSourceRow> paragraph(const std::string& value)
{
    std::vector<PanelTextSourceRow> rows;
    for (const auto& part : wrapLines(value, 200))
        if (!part.empty()) rows.push_back({.text = part, .spacingAfter = 4});
    return rows;
}

struct EquipmentGlossaryTerm : UiRegion
{
    using Key = std::pair<int, int>;
    explicit EquipmentGlossaryTerm(Key position) : key(position) {}
    Key key;
};
}

struct ChessPreparationScreen::EquipmentPopover : UiFocusGroup
{
    explicit EquipmentPopover(ChessPreparationScreen& screen)
        : screen(screen), body(addChild<ChessGlossaryScrollArea>()), termControls(*body)
    {
        close = addChild<UiRegion>();
        setVisible(false);
    }

    void show(int id, bool pinned = false)
    {
        if (!getVisible() || equipmentId != id)
        {
            body->scrollBy({ -body->offset().x, -body->offset().y });
        }
        equipmentId = id;
        const auto* equipment = equipmentInstance(screen.session_.state(), id);
        assert(equipment);
        const auto metadata = chessEquipmentMetadata(screen.session_.content(), equipment->itemId);
        const auto* wearer = rosterPiece(screen.session_.state(), equipment->assignedChessInstanceId);
        const auto* recipient = screen.view_ == View::Equipment ? rosterPiece(screen.session_.state(), screen.selection_.instanceId) : wearer;
        title = metadata.name;
        tier = chessRewardTierColor(metadata.tier);
        const std::string owner = wearer ? screen.session_.content().role(wearer->roleId)->Name : "行囊";
        context = recipient && recipient != wearer ? owner + " → " + screen.session_.content().role(recipient->roleId)->Name : wearer ? owner + " · 已裝備" :
                                                                                                                                        "未裝備";
        constexpr int width = 500;
        text = layoutPanelText(panelTextRowsForEquipment(metadata, recipient ? std::optional{ recipient->roleId } : std::nullopt),
            width - 60, 17, pinned);
        const int height = std::min(screen.bounds().h - 144, std::max(200, text.height + 154));
        const auto frame = UiGeometry::placeNear(screen.inspector_, { width, height },
            { 16, 80, screen.bounds().w - 32, screen.bounds().h - 152 },
            UiGeometry::Side::Left, UiGeometry::Alignment::Center);
        const int x = frame.x, y = frame.y;
        setPosition(x, y).setSize(width, height);
        body->layout({ x + 20, y + 84, width - 60, height - 154 }, { width - 60, text.height });
        close->setFrame({ x + width - 52, y + 8, 44, 44 });
        setVisible(true);
    }

    void hide()
    {
        setVisible(false);
        if (screen.focusedChild() == this)
        {
            screen.controls_->focus();
        }
    }

    void layout() override
    {
        body->clearTerms();
        termControls.beginLayout();
        targets.clear();
        textDrawing = {};
        const bool interactive = screen.popoverShield_->getVisible();
        const auto viewport = body->state().viewport();
        auto recording = UIRenderer::getInstance()->record(textDrawing);
        UIRenderer::getInstance()->pushClip(viewport);
        for (const auto& row : text.lines)
        {
            const int y = viewport.y + row.y - static_cast<int>(body->offset().y);
            if (y + row.fontSize <= viewport.y || y >= viewport.y + viewport.h) continue;
            if (!interactive)
            {
                Font::getInstance()->draw(row.text, row.fontSize, viewport.x + row.indentPixels, y, panelTextColor(row.tone));
                continue;
            }
            for (const auto& mark : drawChessTermLine(row, viewport.x + row.indentPixels, y, panelTextColor(row.tone)))
            {
                if (const auto clipped = UiGeometry::intersection(mark.frame, viewport))
                {
                    auto action = chessGlossaryAction(screen, *clipped, mark.topic);
                    auto& control = termControls.place({mark.sourceRow, mark.sourceOffset}, *clipped, {}, true);
                    body->addTerm(control, std::move(action));
                    targets.push_back({mark.topic, &control});
                }
            }
        }
        UIRenderer::getInstance()->popClip();
        termControls.endLayout();
    }

    void draw() override
    {
        const auto frame = bounds();
        fill({ frame.x - 4, frame.y + 4, frame.w + 8, frame.h + 4 }, { 0, 0, 0, 65 }, 10);
        fill(frame, { 29, 26, 23, 250 }, 8);
        outline(frame, { 177, 158, 120, 90 }, 8);
        fill({ frame.x + 20, frame.y + 20, 3, 28 }, tier);
        Font::getInstance()->draw(title, 22, frame.x + 36, frame.y + 24, tier);
        Font::getInstance()->draw(context, 15, frame.x + 36, frame.y + 54, muted);
        controlSurface(close->bounds(), close->interaction());
        const auto button = close->bounds();
        screen.icon(Icon::Close, { button.x + 12, button.y + 12, 20, 20 }, muted);
        UIRenderer::getInstance()->draw(textDrawing);
        body->drawScrollbars();
        Font::getInstance()->draw(body->maximum().y > 0 ? "滾輪／拖曳／Page Up、Down 捲動" : screen.popoverShield_->getVisible() ? "已固定 · 點外側或按 Esc 關閉" :
                                                                                                                                              "點選裝備可固定說明",
            14, frame.x + 20, frame.y + frame.h - 30, muted);
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.action == UiNavigation::Next || navigation.action == UiNavigation::Previous)
        {
            return false;
        }
        body->scroll(navigation);
        return true;
    }

    ChessPreparationScreen& screen;
    ChessGlossaryScrollArea* body;
    UiKeyedControls<EquipmentGlossaryTerm> termControls;
    UiRegion* close{ };
    std::vector<ChessTermTarget> targets;
    UIRenderer::Drawing textDrawing;
    int equipmentId{ };
    std::string title;
    std::string context;
    Color tier{ };
    PanelTextLayout text;
};

struct ChessPreparationScreen::Cards : Widget
{
    explicit Cards(ChessPreparationScreen& screen) : screen(screen) { setEnabled(false); }

    ChessPreparationScreen& screen;

    void draw() override
    {
        const auto now = Engine::getTicks();
        // Draw stationary cards first and moving cards on top; tutorial overlays are still drawn by later children.
        for (const bool moving : { false, true })
        {
            for (const auto& card : screen.pieceCards_)
            {
                const auto motion = screen.cardMotions_.find(card.piece.instanceId);
                const bool active = motion != screen.cardMotions_.end() && motion->second.active(now);
                if (active == moving)
                {
                    screen.drawPieceCard(card, active ? motion->second.frame(now) : card.frame);
                }
            }
        }
        // Shop highlight encloses the full recruit card including the separate price button below it.
        for (const auto& card : screen.shopCards_)
        {
            if (card.emphasis.animated)
            {
                attentionOutline(card.frame, card.emphasis.color, card.emphasis.thickness);
            }
            fill({ card.frame.x + 1, card.frame.y + 3, 3, card.frame.h - 6 }, card.tier);
            if (card.banned)
            {
                bannedOutline(card.frame);
            }
        }
    }
};

struct ChessPreparationScreen::Guide : UiFocusGroup
{
    UIRenderer::Drawing content;

    void draw() override { UIRenderer::getInstance()->draw(content); }
};

ChessPreparationScreen::ChessPreparationScreen(const ChessGameSession &session, ChessGuiSessionAdapter &controller)
    : session_(session), controller_(controller)
{
    controls_ = addChild<UiFocusGroup>();
    addChild<Cards>(*this);
    guide_ = addChild<Guide>();
    popoverShield_ = addChild<UiRegion>(UiRect{ 0, 0, 1280, 720 });
    popoverShield_->setVisible(false);
    equipmentPopover_ = addChild<EquipmentPopover>(*this);
    auto closePopover = [this]
    {
        dismissEquipmentPopover();
    };
    popoverShield_->onClick(closePopover);
    equipmentPopover_->close->onClick(std::move(closePopover));
    equipmentPopover_->onHover([]
        {
        });
    onHover([this]
        {
            clearPreview();
        },
        { .delay = std::chrono::milliseconds(240) });
    onBack([this]
        {
            return dismiss();
        });
    onOpen([this]
        {
            clearPointerInteraction();
            touchInput_ = GameUtil::isMobileDevice();
            confirmation_.reset();
            touchHint_.clear();
            singleClickMovement_ = SystemSettings::getInstance()->data().preparationSingleClick;
            guideStep_ = SystemSettings::getInstance()->data().preparationGuideSeen ? -1 : 0;
            rebuild();
        });
    onShortcut(K_Q, [this] -> UiTask<void>
        {
            if (replacementIncomingId_ >= 0)
            {
                back();
            }
            else if (guideStep_ >= 0)
            {
                finishGuide();
            }
            else
            {
                co_await complete(0);
            }
            co_return;
        });
    // Keep rendering Leigu Mountain and weather; scene animations continue running through the scene lifecycle.
}

void ChessPreparationScreen::panel(UiRect frame)
{
    fill(frame, panelFill, Spacing::panelCorner);
}

void ChessPreparationScreen::text(std::string value, int x, int y, int size, Color color, int width, int lines)
{
    if (width <= 0)
    {
        Font::getInstance()->draw(value, size, x, y, color);
    }
    else
    {
        ChessUiStyle::label(value, size, x, y, color, width, lines);
    }
}

void ChessPreparationScreen::image(std::string group, int id, UiRect frame)
{
    ChessUiStyle::asset(group, id, frame, true);
}

void ChessPreparationScreen::icon(Icon symbol, UiRect frame, Color color)
{
    ChessUiStyle::asset("chess-preparation", iconId(symbol), frame, false, color);
}

ChessPreparationScreen::Control& ChessPreparationScreen::button(std::string key, UiRect frame, std::string label,
    UiAction action, ChessPreparationButtonOptions options)
{
    return button(*controls_, std::move(key), frame, std::move(label), std::move(action), std::move(options));
}

ChessPreparationScreen::Control& ChessPreparationScreen::button(UiFocusGroup& parent, std::string key, UiRect frame, std::string label,
    UiAction action, ChessPreparationButtonOptions options)
{
    if (replacementIncomingId_ >= 0 && key != "replace-cancel")
    {
        options.enabled = false;
    }
    auto& control = addControl(parent, std::move(key), frame, std::move(options.tooltip), std::move(action));
    control.setEnabled(options.enabled);
    control.appearance = ButtonAppearance{ .label = std::move(label), .selected = options.selected, .treatment = options.treatment, .color = options.color, .icon = options.icon, .iconSize = options.iconSize };
    return control;
}

void ChessPreparationScreen::Control::draw()
{
    if (appearance)
    {
        const auto& [label, selected, treatment, color, symbol, iconSize] = *appearance;
        const auto state = interaction();
        const bool armed = screen.confirmation_.armedKey == key;
        const bool confirming = armed && !confirmationLabel.empty();
        const auto* caption = &label;
        if (confirming)
        {
            caption = &confirmationLabel;
        }
        const bool highlighted =
            enabled() && ((!screen.touchInput_ && state.hovered) || armed || getState() == NodePress);
        const auto frame = bounds();
        const int symbolSize = std::min({ iconSize, frame.h - 8,
            caption->empty() ? frame.w : std::max(24, frame.w - 24 - Font::getTextDrawSize(*caption) * 8) });
        controlButton(frame, *caption, 20,
                      { .hovered = highlighted,
                        .selected = selected,
                        .focused = (state.focused || armed) && enabled(),
                        .disabled = !enabled(),
                        .primary = treatment == Treatment::Primary,
                        .action = treatment == Treatment::Action,
                        .destructive = confirming,
                        .quiet = treatment == Treatment::Quiet },
                      symbol, color, symbolSize, color);
    }
    UIRenderer::getInstance()->draw(content);
    if (attention)
    {
        attentionOutline(bounds(), *attention, attentionThickness);
    }
}

void ChessPreparationScreen::rebuild(std::string focus)
{
    if (focus.empty())
    {
        focus = focusKey();
    }
    controls_->clearChilds();
    glossaryTargets_.clear();
    guide_->clearChilds();
    guide_->setVisible(guideStep_ >= 0);
    content_ = { };
    guide_->content = { };
    controls_->focus();
    tooltip_.reset();
    equipmentPopover_->hide();
    popoverShield_->setVisible(false);
    press_.cancelPress();
    avatarDrag_.reset();
    selection_.reconcile(session_.state());
    observation_ = session_.observe();
    w_ = Engine::getInstance()->getUIWidth();
    h_ = Engine::getInstance()->getUIHeight();
    pieceCards_.clear();
    shopCards_.clear();
    rosterOrder_.reconcile(session_.state());
    constexpr int gutter = 8;
    roadmap_ = { 16, 68, w_ - 32, 38 };
    UiRect main{ 16, 112, w_ - 32, h_ - 112 - 12 };
    footer_ = UiGeometry::takeBottom(main, 52 + (observation_.deploymentOverflow > 0 ? 24 : 0), gutter);
    inspector_ = UiGeometry::takeRight(main, std::max(300, w_ * 28 / 100), gutter);
    shop_ = UiGeometry::takeBottom(main, 172, gutter);
    bench_ = UiGeometry::takeBottom(main, 112, gutter);
    team_ = main;
    {
        auto recording = UIRenderer::getInstance()->record(content_);
        header();
        progressionStrip();
        roster();
        shop();
        inspector();
        footer();
    }
    if (guideStep_ >= 0)
    {
        guide();
    }
    for (auto& control : controls())
    {
        if (!control.enabled())
        {
            control.shortcut = { };
        }
        control.bindPreview();
    }
    layout();
    if (guideStep_ >= 0 && !guideAllows(focus))
    {
        focus = "guide-next";
    }
    if (auto* focused = findControl(focus); focused && focused->enabled() && focused->getVisible())
    {
        focused->focus();
    }
    else
    {
        controls_->navigateFocus({ UiNavigation::Next });
    }
}

void ChessPreparationScreen::header()
{
    panel({16, 10, w_ - 32, 52});
    const std::string stageText = observation_.campaignComplete
        ? std::format("通關 · {}", chessDifficultyDisplayName(observation_.difficulty))
        : std::format("{}/{} 關 · {}", observation_.fight + 1, session_.content().balance().totalFights,
              chessDifficultyDisplayName(observation_.difficulty));
    const Color stageColor = observation_.campaignComplete ? positive
        : observation_.difficulty == Difficulty::Hard ? negative
        : observation_.difficulty == Difficulty::Easy ? positive : gold;
    button("difficulty", { 24, 14, 168, 44 }, stageText, [this](UiFlow ui) -> UiTask<void>
        {
            co_await showChessProgressionScreen(ui, session_);
        },
        { .tooltip = "開啟江湖賽程圖，查看後續關卡、獎勵與關隘預告", .color = stageColor, .icon = Icon::Mountain, .iconSize = 24 });
    button("economy", { 200, 14, 100, 44 }, std::to_string(observation_.money), [this]
        {
            navigate(View::Information, -1, "economy");
        },
        { .tooltip = "查看金幣、利息與勝利收入", .color = gold, .icon = Icon::Coin });
    icon(Icon::Right, {288, 30, 12, 12}, muted);
    auto& level = button("level", { 308, 14, 246, 44 }, { }, [this]
        {
            navigate(View::Information, -1, "level");
        },
        { .tooltip = "查看經驗、修練與商店機率" });
    {
        auto recording = UIRenderer::getInstance()->record(level.content);
        icon(Icon::Cultivation, { 316, 23, 26, 26 });
        text(std::format("等級 {}", observation_.level + 1), 352, 25, 20, context);
        text(observation_.level < session_.content().balance().maxLevel ? std::format("經驗 {} / {}", observation_.experience, observation_.experienceForNextLevel) : "已滿級", 438, 28, 16, positive);
        icon(Icon::Right, { 540, 30, 12, 12 }, muted);
    }
    const int x = 570;
    button("talent", { x, 14, 124, 44 }, observation_.talentName, [this]
        {
            navigate(View::Information, -1, "talent");
        },
        { .tooltip = "查看天賦說明與效果", .icon = Icon::Spark });
    button("neigongs", { x + 132, 14, 72, 44 }, std::to_string(observation_.obtainedNeigongIds.size()), [this]
        {
            navigate(View::Neigongs);
        },
        { .tooltip = "已獲得內功與效果", .icon = Icon::Book });
    const int remainingBans = std::max(0, observation_.maximumBanCount - static_cast<int>(observation_.bans.size()));
    button("bans", { x + 212, 14, 136, 44 }, std::format("禁({})", remainingBans), [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::ManageBans);
        },
        { .tooltip = "管理已見角色的永久封禁；括號內為剩餘名額", .icon = Icon::Ban });
    UiRect utilities{ 24, 14, w_ - 48, 44 };
    const auto systemFrame = UiGeometry::takeRight(utilities, 44, 6);
    const auto collapseFrame = UiGeometry::takeRight(utilities, 44, 6);
    const auto guideFrame = UiGeometry::takeRight(utilities, 44);
    button("guide", guideFrame, "", [this]
        {
            clearPointerInteraction();
            guideStep_ = 0;
            rebuild();
        },
        { .tooltip = "重看操作導覽", .icon = Icon::Help, .iconSize = 24 });
    button("collapse", collapseFrame, "", resultAction(0),
        { .tooltip = "收起整備，欣賞場景；Q 再次開啟", .icon = Icon::Collapse, .iconSize = 24 });
    button("system", systemFrame, "", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::OpenSystemMenu);
        },
        { .tooltip = "系統選單", .icon = Icon::Sliders, .iconSize = 24 });
}

void ChessPreparationScreen::progressionStrip()
{
    panel(roadmap_);
    const auto roadmap = buildChessProgressionRoadmap(session_.state(), session_.content());
    const auto* activeAct = roadmap.currentAct();
    if (!activeAct)
    {
        return;
    }
    const auto& theme = chessStageThemeInfo(activeAct->theme);
    const Color accent{ theme.accentR, theme.accentG, theme.accentB, 255 };
    UIRenderer::getInstance()->pushClip(roadmap_);
    asset("chess-stage-strips", static_cast<int>(activeAct->theme), roadmap_, false);
    UIRenderer::getInstance()->popClip();
    fill(roadmap_, { 20, 18, 17, 155 }, Spacing::panelCorner);

    // Left: current Act & venue button opening the full roadmap.
    const UiRect actButtonFrame{ roadmap_.x + 6, roadmap_.y + 3, 198, roadmap_.h - 6 };
    auto& actBtn = button("roadmap-open", actButtonFrame, { }, [this](UiFlow ui) -> UiTask<void>
        {
            co_await showChessProgressionScreen(ui, session_);
        },
        { .tooltip = "點擊展開完整江湖賽程圖，查看所有章節與獎勵預告" });
    {
        auto recording = UIRenderer::getInstance()->record(actBtn.content);
        fill({ actButtonFrame.x + 2, actButtonFrame.y + 4, 4, actButtonFrame.h - 8 }, accent, 2);
        icon(Icon::Map, { actButtonFrame.x + 8, actButtonFrame.y + 6, 20, 20 }, accent);
        text(std::format("第{}卷 · {}", activeAct->actIndex + 1, activeAct->venueName), actButtonFrame.x + 32, actButtonFrame.y + 8, 15, ink, actButtonFrame.w - 46);
        icon(Icon::Right, { actButtonFrame.x + actButtonFrame.w - 16, actButtonFrame.y + 10, 12, 12 }, muted);
    }

    // Center: current Act's nodes + optional next-Act peek.
    const int nextActIndex = activeAct->actIndex + 1;
    const bool hasNextAct = nextActIndex < static_cast<int>(roadmap.acts.size());
    const int nodeCount = static_cast<int>(activeAct->nodeIds.size());
    const int trackX = actButtonFrame.x + actButtonFrame.w + 8;
    const int statusWidth = 154;
    const int nextActPeekW = hasNextAct ? 142 : 0;
    const int trackW = roadmap_.x + roadmap_.w - trackX - statusWidth - nextActPeekW - (hasNextAct ? 18 : 10);
    const int gap = 8;
    const int nodeW = std::max(100, (trackW - gap * std::max(0, nodeCount - 1)) / std::max(1, nodeCount));

    auto rewardColor = [](ChessProgressionRewardKind kind) -> Color
    {
        switch (kind)
        {
        case ChessProgressionRewardKind::Equipment: return context;
        case ChessProgressionRewardKind::TalentEquipment: return gold;
        case ChessProgressionRewardKind::Neigong: return positive;
        case ChessProgressionRewardKind::ForcedBan: return exclusive;
        case ChessProgressionRewardKind::DivineWeaponShop: return gold;
        }
        return ink;
    };

    for (int i = 0; i < nodeCount; ++i)
    {
        const int nodeId = activeAct->nodeIds[static_cast<std::size_t>(i)];
        const auto* node = roadmap.node(nodeId);
        if (!node) continue;
        const UiRect frame{ trackX + i * (nodeW + gap), roadmap_.y + 3, nodeW, roadmap_.h - 6 };
        if (i + 1 < nodeCount)
        {
            const bool traversed = roadmap.campaignComplete || nodeId < roadmap.currentNodeId;
            fill({ frame.x + frame.w + 2, frame.y + frame.h / 2 - 1, gap - 4, 2 },
                traversed ? Color{ positive.r, positive.g, positive.b, 180 } : Color{ gold.r, gold.g, gold.b, 90 });
        }

        const bool completed = roadmap.campaignComplete || node->id < roadmap.currentNodeId;
        const bool current = !roadmap.campaignComplete && node->id == roadmap.currentNodeId;
        auto& ctrl = button(std::format("roadmap-node:{}", node->id), frame, { },
            [this, id = node->id](UiFlow ui) -> UiTask<void>
            {
                co_await showChessProgressionScreen(ui, session_, id);
            },
            { .selected = current });
        ctrl.tooltipBelow = true;
        if (current)
        {
            ctrl.attention = gold;
            ctrl.attentionThickness = 2;
        }
        ctrl.tooltipRows.push_back({
            .text = node->isFinal ? std::format("第 {} 關 · 終局決戰", node->fightNumber)
                : node->isMilestone ? std::format("第 {} 關 · 關隘試煉", node->fightNumber)
                : std::format("第 {} 關", node->fightNumber),
            .spacingAfter = 4,
            .tone = PanelTextTone::Heading,
        });
        ctrl.tooltipRows.push_back({
            .text = std::format("敵方 {} 名（{}–{}★） · 基礎賞金 +{} 金 · +{} 經驗",
                node->enemyCount, node->enemyMinStar, node->enemyMaxStar, node->baseGold, node->experience),
        });
        if (node->enemyEquipmentCount > 0)
        {
            ctrl.tooltipRows.push_back({
                .text = std::format("敵方持械：{} 名敵人（最高 {} 階{}）",
                    node->enemyEquipmentCount, node->enemyEquipmentMaxTier, node->enemyDualEquipment ? " · 雙裝備" : ""),
            });
        }
        for (const auto& reward : node->rewards)
        {
            ctrl.tooltipRows.push_back({ .text = reward.detail, .tone = PanelTextTone::Effect });
        }
        ctrl.tooltipRows.push_back({ .text = "點擊開啟完整賽程圖", .tone = PanelTextTone::Inactive });

        auto recording = UIRenderer::getInstance()->record(ctrl.content);
        const Color barColor = current ? gold : completed ? positive : node->isMilestone ? gold : accent;
        fill({ frame.x + 1, frame.y + 3, 3, frame.h - 6 }, barColor);
        const std::string numLabel = node->isFinal ? std::format("{} 決戰", node->fightNumber)
            : node->isMilestone ? std::format("{} 關隘", node->fightNumber)
            : std::format("第{}關", node->fightNumber);
        text(numLabel, frame.x + 8, frame.y + 8, 14, current ? gold : completed ? positive : ink);

        int tagX = frame.x + 6 + Font::getTextDrawSize(numLabel) * 7 + 5;
        const int maxTagX = frame.x + frame.w - 3;
        auto drawTag = [&](const std::string& labelText, Color c)
        {
            const int tw = Font::getTextDrawSize(labelText) * 6 + 6;
            if (tagX + tw > maxTagX) return;
            fill({ tagX, frame.y + 7, tw, 18 }, { 22, 20, 18, 210 }, 3);
            outline({ tagX, frame.y + 7, tw, 18 }, { c.r, c.g, c.b, 130 }, 3);
            text(labelText, tagX + 3, frame.y + 9, 12, c);
            tagX += tw + 3;
        };
        for (const auto& reward : node->rewards)
        {
            drawTag(reward.shortLabel, rewardColor(reward.kind));
        }
        if (node->enemyEquipmentCount > 0)
        {
            drawTag(std::format("械{}", node->enemyEquipmentCount), negative);
        }
        else if (completed && node->rewards.empty())
        {
            text("已破", frame.x + frame.w - 34, frame.y + 9, 13, positive);
        }
    }

    if (hasNextAct)
    {
        const auto& nextAct = roadmap.acts[static_cast<std::size_t>(nextActIndex)];
        const auto& nextTheme = chessStageThemeInfo(nextAct.theme);
        const Color nextAccent{ nextTheme.accentR, nextTheme.accentG, nextTheme.accentB, 255 };
        const int peekX = trackX + nodeCount * nodeW + std::max(0, nodeCount - 1) * gap + 8;
        const UiRect peekFrame{ peekX, roadmap_.y + 3, nextActPeekW, roadmap_.h - 6 };
        const int firstNextId = nextAct.nodeIds.empty() ? -1 : nextAct.nodeIds.front();
        auto& peekBtn = button("roadmap-next-act", peekFrame, { },
            [this, firstNextId](UiFlow ui) -> UiTask<void>
            {
                co_await showChessProgressionScreen(ui, session_, firstNextId);
            },
            { .tooltip = std::format("下一卷：{}（{}）", nextAct.title, nextTheme.venueName) });
        peekBtn.tooltipBelow = true;
        auto recording = UIRenderer::getInstance()->record(peekBtn.content);
        fill({ peekFrame.x + 1, peekFrame.y + 3, 3, peekFrame.h - 6 }, nextAccent);
        text(std::format("→ 第{}卷·{}", nextAct.actIndex + 1, nextTheme.venueName), peekFrame.x + 8, peekFrame.y + 8, 13, nextAccent, peekFrame.w - 12);
    }

    // Right: concise milestone countdown.
    const int statusX = roadmap_.x + roadmap_.w - statusWidth;
    if (roadmap.campaignComplete)
    {
        text("本局已通關 · 遠征開放", statusX, roadmap_.y + 11, 14, positive, statusWidth - 8);
    }
    else if (const auto* cur = roadmap.currentNode())
    {
        if (cur->isFinal)
        {
            text("本場為終局決戰！", statusX, roadmap_.y + 11, 14, negative, statusWidth - 8);
        }
        else if (cur->isMilestone)
        {
            text("本場關隘 · 勝得內功", statusX, roadmap_.y + 11, 14, gold, statusWidth - 8);
        }
        else
        {
            int dist = 0;
            for (int id = cur->id + 1; id < static_cast<int>(roadmap.nodes.size()); ++id)
            {
                ++dist;
                if (roadmap.nodes[static_cast<std::size_t>(id)].isMilestone)
                {
                    break;
                }
            }
            text(std::format("距關隘戰尚餘 {} 場", dist), statusX, roadmap_.y + 11, 14, muted, statusWidth - 8);
        }
    }
}

void ChessPreparationScreen::pieceCard(const ChessSessionPiece& piece, UiRect frame, bool compact)
{
    pieceCards_.push_back({piece, frame, compact});
    const auto* role = session_.content().role(piece.roleId);
    assert(role);
    if (replacementIncomingId_ >= 0)
    {
        auto& card = addControl(*controls_, std::format("piece:{}", piece.instanceId), frame, {},
            [this, outgoing = piece.instanceId](UiFlow ui)
            {
                const int incoming = std::exchange(replacementIncomingId_, -1);
                requestAction(ui, chessPreparationReplacement(session_.state(), incoming, outgoing), "已替換出戰");
            });
        card.setEnabled(piece.deployed);
        return;
    }
    const int tier = session_.content().effectiveTier(piece.roleId, session_.state().backboneConvertedRoleId);
    auto& card = addControl(*controls_, std::format("piece:{}", piece.instanceId), frame,
        std::format("{} {} · {}；{}{}{}", role->Name, chessStars(piece.star), chessPieceCostLabel(role->Cost, tier),
            singleClickMovement_ ? "單擊" : "雙擊", piece.deployed ? "下陣" : "上陣",
            piece.deployed ? "，拖曳排序或移至候補" : "，或拖曳至出戰"),
        [this, id = piece.instanceId]
        {
            selectPiece(id);
        });
    card.avatarSource = AvatarSource{
        piece.deployed ? AvatarSource::Kind::Lineup : AvatarSource::Kind::Bench, piece.instanceId, role->HeadID};
    card.shortcut = [this, id = piece.instanceId](UiFlow ui)
    {
        selection_.selectPiece(id);
        characterInspector_ = { };
        deploy(ui);
    };
    for (const auto& [equipment, itemFrame] : pieceEquipmentFrames(pieceCards_.back(), frame))
    {
        const auto& item = session_.state().equipmentInventory.at(equipment);
        auto& gear = addControl(*controls_, std::format("piece-gear:{}:{}", piece.instanceId, equipment), itemFrame,
            session_.content().item(item.itemId)->name,
            [this, id = piece.instanceId, equipment]
            {
                navigate(View::Equipment);
                selection_.selectPiece(id);
                equipmentId_ = equipment;
                equipmentType_ = equipmentDefinition(
                    session_.content(),
                    session_.state().equipmentInventory.at(equipment).itemId)
                                     ->equipType;
                rebuild();
                pinEquipment(equipment);
            });
        gear.equipmentId = equipment;
    }
}

std::vector<std::pair<int, UiRect>> ChessPreparationScreen::pieceEquipmentFrames(const PieceCard& card, UiRect frame) const
{
    std::vector<std::pair<int, UiRect>> result;
    const int portraitSize = std::min(card.compact ? 52 : 64, frame.h - 8);
    const int portraitY = frame.y + (frame.h - portraitSize) / 2;
    int itemX = frame.x + frame.w - 28;
    for (int equipment : {card.piece.armorInstanceId, card.piece.weaponInstanceId})
    {
        if (equipment < 0) continue;
        const bool namedBench = card.compact && benchNames_;
        const int itemSize = namedBench ? 20 : 26;
        result.push_back({equipment, {itemX,
            namedBench ? frame.y + 18 : card.compact ? frame.y + frame.h - 28 : portraitY + portraitSize - 28,
            itemSize, itemSize}});
        itemX -= itemSize + 2;
    }
    return result;
}

void ChessPreparationScreen::drawPieceCard(const PieceCard& card, UiRect frame)
{
    const auto& piece = card.piece;
    const bool compact = card.compact;
    const auto* role = session_.content().role(piece.roleId);
    assert(role);
    const int cost = session_.content().effectiveTier(piece.roleId, session_.state().backboneConvertedRoleId);
    const Color tier = chessPieceTierColor(cost);
    const auto key = std::format("piece:{}", piece.instanceId);
    const bool moving = cardMotions_.contains(piece.instanceId) && cardMotions_.at(piece.instanceId).active(Engine::getTicks());
    const auto* control = findControl(key);
    auto state = control->interaction();
    state.hovered = !moving && ((!touchInput_ && state.hovered) || control->getState() == NodePress);
    state.selected = selection_.instanceId == piece.instanceId;
    controlSurface(frame, state);
    if (replacementIncomingId_ >= 0 && piece.deployed)
        attentionOutline(frame, context, state.hovered || state.focused ? 3 : 1);
    fill({frame.x + 1, frame.y + 3, 3, frame.h - 6}, tier);
    if (Engine::getTicks() < arrivalUntil_ && std::ranges::contains(arrivalIds_, piece.instanceId))
    {
        const uint8_t alpha = static_cast<uint8_t>(40 + 36 * (1 + std::sin(Engine::getTicks() / 110)));
        Color arrival = arrivalMerged_ ? Color{255, 215, 0, alpha} : Color{100, 200, 255, alpha};
        fill({frame.x + 5, frame.y + 2, frame.w - 7, frame.h - 4}, arrival, 4);
    }
    const int portraitSize = std::min(compact ? 52 : 64, frame.h - 8);
    const int portraitY = frame.y + (frame.h - portraitSize) / 2;
    asset("head", role->HeadID, {frame.x + 6, portraitY, portraitSize, portraitSize}, true);
    if (!compact)
    {
        label(role->Name, 18, frame.x + portraitSize + 10, portraitY + 6, ink, frame.w - portraitSize - 16);
        if (cost != role->Cost)
            label(chessPieceCostLabel(role->Cost, cost), 14, frame.x + portraitSize + 10,
                portraitY + 27, tier, frame.w - portraitSize - 16);
        // Keep stars along the bottom edge of the portrait and equipment in the bottom-right so 3-star badges and 2 items never overlap.
        const UiRect stars{ frame.x + 6, portraitY + portraitSize - 16, portraitSize, 18 };
        fill(stars, {25, 23, 22, 190}, 3);
        Font::getInstance()->draw(chessStars(piece.star), 14, stars.x + (stars.w - piece.star * 14) / 2, stars.y + 1, gold);
    }
    else
    {
        Font::getInstance()->draw(chessStars(piece.star), 14, frame.x + 5, frame.y + 2, gold);
        if (benchNames_)
        {
            const UiRect caption{ frame.x + 4, frame.y + frame.h - 20, frame.w - 8, 20 };
            fill(caption, panelFill, 3);
            label(role->Name, 14, caption.x + 2, caption.y + 2, ink, caption.w - 4);
        }
    }
    for (const auto& [equipment, itemFrame] : pieceEquipmentFrames(card, frame))
    {
        const auto& item = session_.state().equipmentInventory.at(equipment);
        const bool hover = !moving && !touchInput_ && itemFrame.contains(PointerInput::instance().logicalPointerUiPosition());
        if (hover)
        {
            controlSurface(itemFrame, { .hovered = true });
        }
        asset("item", session_.content().item(item.itemId)->id,
            {itemFrame.x + 1, itemFrame.y + 1, itemFrame.w - 2, itemFrame.h - 2}, true);
    }
    const auto feedback = std::ranges::find(luckFeedback_, piece.instanceId, &LuckFeedback::instanceId);
    if (feedback == luckFeedback_.end() || Engine::getTicks() >= feedback->until) return;
    const double remaining = feedback->until - Engine::getTicks();
    const double progress = 1.0 - remaining / 1800.0;
    const double opacity = std::min(1.0, remaining / 500.0);
    const Color glow{gold.r, gold.g, gold.b, static_cast<uint8_t>((60 + 30 * std::sin(progress * 18)) * opacity)};
    fill({frame.x + 2, frame.y + 2, frame.w - 4, frame.h - 4}, glow, 4);
    const int badgeX = frame.x + (frame.w - 56) / 2;
    const int badgeY = frame.y + std::max(0, (frame.h - 30) / 2 - static_cast<int>(progress * 16));
    fill({badgeX, badgeY, 56, 28}, {29, 26, 23, static_cast<uint8_t>(230 * opacity)}, 4);
    const Color color{gold.r, gold.g, gold.b, static_cast<uint8_t>(255 * opacity)};
    icon(Icon::Luck, { badgeX + 3, badgeY + 2, 24, 24 }, color);
    Font::getInstance()->draw(std::format("+{}", feedback->stacks), 16, badgeX + 29, badgeY + 6, color);
}

std::map<int, UiRect> ChessPreparationScreen::cardFrames() const
{
    std::map<int, UiRect> frames;
    const auto now = Engine::getTicks();
    for (const auto& card : pieceCards_)
    {
        const auto motion = cardMotions_.find(card.piece.instanceId);
        frames.emplace(card.piece.instanceId, motion == cardMotions_.end() ? card.frame : motion->second.frame(now));
    }
    return frames;
}

void ChessPreparationScreen::animateCardsFrom(const std::map<int, UiRect>& previous)
{
    cardMotions_.clear();
    const auto now = Engine::getTicks();
    for (const auto& card : pieceCards_)
    {
        const auto found = previous.find(card.piece.instanceId);
        if (found == previous.end()) continue;
        const auto& from = found->second;
        const auto& to = card.frame;
        if (from.x != to.x || from.y != to.y || from.w != to.w || from.h != to.h)
            cardMotions_.emplace(card.piece.instanceId, ChessPreparationCardMotion{from, to, now});
    }
}

void ChessPreparationScreen::roster()
{
    panel(team_);
    panel(bench_);
    const int deployed = static_cast<int>(std::ranges::count(observation_.roster, true, &ChessSessionPiece::deployed));
    const auto deployedLabel = std::format("出戰 {}/", deployed);
    const auto capacityLabel = std::to_string(observation_.maximumDeployment);
    const int capacityX = team_.x + 12 + Font::getTextDrawSize(deployedLabel) * 12;
    const int capacityWidth = Font::getTextDrawSize(capacityLabel) * 12;
    const Color deploymentColor = observation_.deploymentOverflow > 0 ? negative : gold;
    const Color capacityColor = observation_.deploymentOverflow > 0 ? negative
        : observation_.deploymentBonus > 0 ? positive : gold;
    auto& capacityControl = button("deployment-info", { team_.x + 6, team_.y + 4, capacityX + capacityWidth - team_.x, 40 }, "", [this]
        {
            navigate(View::Information, -1, "level");
        });
    auto& capacityTooltip = capacityControl.tooltipRows;
    capacityTooltip.push_back({.text = std::format("等級名額 {}", observation_.baseDeployment)});
    if (observation_.deploymentBonus > 0)
    {
        capacityTooltip.push_back({.text = std::format("{} +{} · 出戰上限 {}",
            observation_.deploymentBonusSources.front(), observation_.deploymentBonus, observation_.maximumDeployment),
            .tone = PanelTextTone::Effect});
    }
    if (observation_.deploymentOverflow > 0)
        capacityTooltip.push_back({.text = std::format("超出 {} 名；恢復羈絆或減少出戰人數後即可開戰", observation_.deploymentOverflow)});
    {
        auto recording = UIRenderer::getInstance()->record(capacityControl.content);
        text(deployedLabel, team_.x + 12, team_.y + 14, 24, deploymentColor);
        text(capacityLabel, capacityX, team_.y + 14, 24, capacityColor);
    }
    auto combos = chessPreparationCombos(session_.state(), session_.content());
    std::erase_if(combos, [](const auto& combo) { return !combo.progress.active; });
    constexpr int columns = 8;
    constexpr int capacity = columns * 2;
    const UiRect chips{ team_.x + 174, team_.y + 4, team_.w - 186, 80 };
    const int visible = std::min(capacity, static_cast<int>(combos.size()));
    for (int i = 0; i < visible; ++i)
    {
        const auto chip = UiGeometry::gridCell(chips, i, columns, 2, { 4, 0 });
        if (i == capacity - 1 && static_cast<int>(combos.size()) > capacity)
        {
            button("combo-overflow", chip, std::format("+{}", combos.size() - i), [this](UiFlow ui) -> UiTask<void>
                {
                    co_await showChessComboOverview(ui, session_.content(), session_.state(), -1);
                },
                { .tooltip = "查看其餘已啟動羈絆", .icon = Icon::More });
            break;
        }
        const auto& [definition, progress] = combos[i];
        const auto& combo = *definition;
        const bool grantsCapacity = std::ranges::contains(observation_.deploymentBonusSources, combo.name);
        const auto metadata = chessComboMetadata(session_.content(), combo, progress.physicalCount, progress.effectiveCount,
            progress.activeThresholdIndex, progress.nextThresholdIndex, progress.contributions,
            EffectDescriptionStyle::Compact, progress.requiredCounts);
        const auto& threshold = metadata.thresholds[metadata.activeThresholdIndex];
        auto& comboControl = button(std::format("combo-chip:{}", combo.id), chip, { }, [this, id = combo.id](UiFlow ui) -> UiTask<void>
            {
                co_await showChessComboOverview(ui, session_.content(), session_.state(), id);
            });
        comboControl.tooltipBelow = true;
        auto& tooltipRows = comboControl.tooltipRows;
        tooltipRows.push_back({.text = combo.name + " · " + threshold.name,
            .spacingAfter = 6, .tone = PanelTextTone::Heading});
        const auto effects = panelTextRowsForEffectDescription(threshold.effects);
        tooltipRows.insert(tooltipRows.end(), effects.begin(), effects.end());
        auto recording = UIRenderer::getInstance()->record(comboControl.content);
        asset("chess-synergies", combo.iconId, { chip.x, chip.y + 2, 36, 36 }, false, grantsCapacity ? positive : gold);
        const auto count = chessCompactComboCount(progress);
        const int countSize = std::min(22, (chip.w - 38) * 2 / Font::getTextDrawSize(count));
        text(count, chip.x + 38, chip.y + (chip.h - countSize) / 2, countSize, grantsCapacity ? positive : ink);
    }
    button("all-combos", { team_.x + 8, team_.y + 44, 150, 40 }, std::format("啟動 {} ›", combos.size()), [this](UiFlow ui) -> UiTask<void>
        {
            co_await showChessComboOverview(ui, session_.content(), session_.state(), -1);
        },
        { .tooltip = "查看全部羈絆與門檻，包含尚未啟動的羈絆", .icon = Icon::Link });
    if (combos.empty()) text("尚無羈絆啟動", team_.x + 186, team_.y + 18, 18, muted);
    const int cardColumns = std::max(deployed, observation_.maximumDeployment) == 11 ? 6 : 5;
    lineupDropArea_ = UiGeometry::inset(team_, 12);
    UiGeometry::takeTop(lineupDropArea_, 76);
    lineupSlots_.clear();
    const int slots = std::max(deployed, observation_.maximumDeployment);
    auto visibleFormation = rosterOrder_.deployed;
    visibleFormation.resize(slots, -1);
    const int cardRows = slots > cardColumns ? 2 : 1;
    for (int slot = 0; slot < slots; ++slot)
    {
        const auto frame = UiGeometry::gridCell(lineupDropArea_, slot, cardColumns, cardRows, { 8, 8 });
        lineupSlots_.push_back(frame);
        const int id = visibleFormation[slot];
        if (id >= 0) pieceCard(session_.state().roster.at(id), frame, false);
        else
        {
            fill(frame, { 12, 11, 10, 32 }, 4);
        }
    }
    const auto& bench = rosterOrder_.bench;
    const int pages = std::max(1, (static_cast<int>(bench.size()) + 9) / 10);
    benchPage_ = std::clamp(benchPage_, 0, pages - 1);
    text(std::format("候補  {}/{}", bench.size(), session_.content().balance().benchSize), bench_.x + 12, bench_.y + 14, 24, gold);
    button("single-click", { bench_.x + 190, bench_.y + 4, 46, 40 }, "", [this]
        {
            singleClickMovement_ = !singleClickMovement_;
            press_.reset();
            auto settings = SystemSettings::getInstance()->snapshot();
            settings.preparationSingleClick = singleClickMovement_;
            SystemSettings::getInstance()->update(settings);
            rebuild();
        },
        { .tooltip = "開啟後單擊上陣或下陣；目的地滿員時無法移動；關閉則單擊查看、雙擊移動", .selected = singleClickMovement_, .icon = Icon::Transfer });
    button("bench-names", { bench_.x + bench_.w - 58, bench_.y + 4, 46, 40 }, "", [this]
        {
            benchNames_ = !benchNames_;
            rebuild();
        },
        { .tooltip = benchNames_ ? "隱藏候補姓名" : "顯示候補姓名", .selected = benchNames_, .icon = Icon::Eye });
    if (pages > 1)
    {
        button("bench-prev", { bench_.x + bench_.w - 170, bench_.y + 4, 46, 40 }, "", [this]
            {
                --benchPage_;
                rebuild();
            },
            { .tooltip = "上一頁候補", .enabled = benchPage_ > 0, .icon = Icon::Left });
        button("bench-next", { bench_.x + bench_.w - 114, bench_.y + 4, 46, 40 }, "", [this]
            {
                ++benchPage_;
                rebuild();
            },
            { .tooltip = "下一頁候補", .enabled = benchPage_ + 1 < pages, .icon = Icon::Right });
    }
    benchDropArea_ = UiGeometry::inset(bench_, 12);
    UiGeometry::takeTop(benchDropArea_, 36);
    for (int slot = 0; slot < 10; ++slot)
    {
        const auto frame = UiGeometry::gridCell(benchDropArea_, slot, 10, 1, { 8, 0 });
        const int index = benchPage_ * 10 + slot;
        if (index < static_cast<int>(bench.size())) pieceCard(session_.state().roster.at(bench[index]), frame, true);
        else
        {
            fill(frame, { 12, 11, 10, 24 }, 4);
        }
    }
}

void ChessPreparationScreen::shop()
{
    panel(shop_);
    text("商店", shop_.x + 12, shop_.y + 16, 24, gold);
    auto& refresh = button("refresh", { shop_.x + shop_.w - 228, shop_.y + 6, 140, 44 }, observation_.freeShopRefreshAvailable ? "免費" : std::format("${}", session_.content().balance().refreshCost), [this](UiFlow ui)
        {
            requestAction(ui, simpleAction(ChessActionType::RefreshShop), "商店已刷新");
        },
        { .tooltip = "刷新商店", .icon = Icon::Refresh });
    refresh.touchConfirmation = true;
    if (observation_.freeShopRefreshAvailable)
    {
        refresh.attention = chessShopRowOutlineStyle(ChessShopRowEmphasis::Merge).color;
    }
    button("lock", { shop_.x + shop_.w - 76, shop_.y + 6, 64, 44 }, "", [this](UiFlow ui)
        {
            auto action = simpleAction(ChessActionType::SetShopLocked);
            action.value = !session_.state().shopLocked;
            requestAction(ui, action, action.value ? "商店已鎖定" : "商店已解鎖");
        },
        { .tooltip = "鎖定商店", .selected = observation_.shopLocked, .icon = Icon::Lock });
    const int pages = std::max(1, (static_cast<int>(observation_.shop.size()) + 5) / 6);
    shopPage_ = std::clamp(shopPage_, 0, pages - 1);
    if (pages > 1)
        button("shop-page", { shop_.x + 244, shop_.y + 6, 112, 44 }, std::format("商店 {}/{} >", shopPage_ + 1, pages), [this, pages]
            {
                shopPage_ = (shopPage_ + 1) % pages;
                rebuild();
            });
    const int columns = std::max(1, std::min(6, static_cast<int>(observation_.shop.size())));
    auto offers = UiGeometry::inset(shop_, 12, 10);
    UiGeometry::takeTop(offers, 42);
    for (int column = 0; column < columns; ++column)
    {
        const int slot = shopPage_ * 6 + column;
        if (slot >= static_cast<int>(observation_.shop.size())) break;
        const auto& offer = observation_.shop[slot];
        const auto frame = UiGeometry::gridCell(offers, column, columns, 1, { 8, 0 });
        if (offer.roleId < 0)
        {
            button(std::format("sold:{}", slot), frame, "已招募", { }, { .enabled = false });
            continue;
        }
        const auto* role = session_.content().role(offer.roleId);
        assert(role);
        const auto analysis = queryChessShopSlot(session_.state(), session_.content(), slot);
        const auto emphasis = chessShopRowEmphasis(session_.state(), role->ID);
        const auto emphasisStyle = chessShopRowOutlineStyle(emphasis);
        const bool banned = session_.state().bannedRoleIds.contains(offer.roleId);
        const Color tier = chessPieceTierColor(offer.tier);
        auto& offerControl = button(std::format("offer:{}:{}", slot, offer.roleId), { frame.x, frame.y, frame.w, frame.h - 40 }, { }, [this, slot]
            {
                selectShop(slot);
            },
            { .tooltip = std::format("{} · {}；雙擊購買，或拖曳至出戰／候補", role->Name, chessPieceCostLabel(role->Cost, offer.tier)), .selected = selection_.shopSlot == slot, .treatment = Treatment::Surface });
        offerControl.avatarSource = AvatarSource{AvatarSource::Kind::Shop, slot, role->HeadID};
        offerControl.shortcut = [this, slot](UiFlow ui)
        {
            buy(ui, slot);
        };
        {
            auto recording = UIRenderer::getInstance()->record(offerControl.content);
            image("head", role->HeadID, { frame.x + 12, frame.y + 2, frame.w - 24, frame.h - 66 });
            if (Save::getInstance()->chessFavorites().contains(role->ID))
                icon(Icon::BookmarkFilled, {frame.x + 7, frame.y + 26, 22, 22}, gold);
            if (offer.tier != role->Cost)
            {
                const UiRect badge{frame.x + 6, frame.y + 6, 62, 19};
                fill(badge, panelFill, 3);
                text(chessPieceCostLabel(role->Cost, offer.tier), badge.x + 3, badge.y + 2, 14, tier, badge.w - 6);
            }
            const int nameWidth = std::min(frame.w - 16, Font::getTextDrawSize(role->Name) * 9);
            text(role->Name, frame.x + (frame.w - nameWidth) / 2, frame.y + frame.h - 62, 18, tier, nameWidth);
            if (emphasis == ChessShopRowEmphasis::Merge)
                icon(Icon::Up, { frame.x + frame.w - 24, frame.y + 5, 18, 18 }, gold);
        }
        shopCards_.push_back({ frame, tier, emphasisStyle, banned });
        const std::string reason = analysis.purchaseError == ChessRuleErrorCode::InsufficientGold ? "金錢不足"
            : analysis.purchaseError == ChessRuleErrorCode::BenchFull ? "候補已滿" : "購買";
        const bool affordable = analysis.purchaseError == ChessRuleErrorCode::None;
        button(std::format("buy:{}", slot), { frame.x, frame.y + frame.h - 40, frame.w, 40 }, std::to_string(analysis.goldCost), [this, slot](UiFlow ui)
            {
                buy(ui, slot);
            },
            { .tooltip = reason == "購買" ? "購買此棋子" : reason, .enabled = affordable, .color = gold, .icon = Icon::Coin, .iconSize = 24 });
    }
}

void ChessPreparationScreen::inspector()
{
    panel(inspector_);
    if (view_ != View::Piece)
    {
        button("back", { inspector_.x + inspector_.w - 98, inspector_.y + 8, 86, 44 }, "返回", [this]
            {
                back();
            },
            { .icon = Icon::Left });
    }
    switch (view_)
    {
    case View::Piece: pieceInspector(); break;
    case View::Equipment: equipmentInspector(); break;
    case View::Information: informationInspector(); break;
    case View::Neigongs:
    case View::Neigong: neigongInspector(); break;
    }
}

void ChessPreparationScreen::pieceInspector()
{
    if (replacementIncomingId_ >= 0)
    {
        const int x = inspector_.x + 12, y = inspector_.y + 16, width = inspector_.w - 24;
        const auto& incoming = session_.state().roster.at(replacementIncomingId_);
        const auto* role = session_.content().role(incoming.roleId);
        assert(role);
        text("替換出戰", x, y, 24, gold);
        image("head", role->HeadID, {x, y + 46, 48, 48});
        text(std::format("換入 {}", role->Name), x + 58, y + 58, 20, ink, width - 58);
        text("點選要換下的棋子", x, y + 112, 18, context, width);
        const int bottom = inspector_.y + inspector_.h - 60;
        button("replace-cancel", { x, bottom, width, 44 }, "取消", [this]
            {
                back();
            });
        return;
    }
    const auto* piece = rosterPiece(session_.state(), selection_.instanceId);
    const int roleId = piece ? piece->roleId : selection_.shopRoleId;
    const auto* role = roleId >= 0 ? session_.content().role(roleId) : nullptr;
    const int x = inspector_.x + 12, y = inspector_.y + 12, width = inspector_.w - 24;
    if (!role)
    {
        text("檢視器", x, y + 4, 24, gold);
        prose(paragraph("選擇出戰、候補或商店的棋子，查看屬性、武學與羈絆"), {x, y + 64, width, 160});
        button("empty-equipment", { x, y + 250, width, 52 }, "裝備行囊", [this]
            {
                navigate(View::Equipment);
            },
            { .icon = Icon::Bag });
        button("empty-combos", { x, y + 314, width, 52 }, "羈絆一覽", [this](UiFlow ui) -> UiTask<void>
            {
                co_await showChessComboOverview(ui, session_.content(), session_.state(), -1);
            },
            { .icon = Icon::Link });
        return;
    }
    const auto character = buildChessCharacterPresentation(
        session_.content(), session_.state(), roleId, piece ? piece->star : 1,
        piece ? piece->instanceId : -1, piece ? ChessCharacterContext::Owned : ChessCharacterContext::Shop);
    const bool showTraining = !characterInspector_.expanded && piece && session_.state().talent == ChessTalentId::LateBloomer
        && (!session_.state().lateBloomerSelectionUsed || piece->lateBloomerChosen);
    const int detailWidth = (width - 12) / 2;
    const std::optional<UiRect> navigationFrame = showTraining ? std::optional(UiRect{ x, inspector_.y + inspector_.h - 120, detailWidth, 44 }) : std::nullopt;
    auto content = composeChessCharacterInspector(character,
        {inspector_.x, inspector_.y, inspector_.w, inspector_.h - 64}, characterInspector_, navigationFrame, true,
        piece ? 0 : 116);
    for (int i = 0; i < static_cast<int>(content.controls.size()); ++i)
    {
        auto control = std::move(content.controls[i]);
        auto drawing = std::move(control.drawing);
        const UiRect area{ control.frame.x, control.frame.y, control.frame.w, control.frame.h };
        const auto activate = [this, control, area](UiFlow ui) -> UiTask<void>
        {
            if (control.infoCard)
            {
                co_await chessInfoPopoverAction(*this, area, *control.infoCard)(ui);
                co_return;
            }
            if (control.equipmentSlot)
            {
                pickEquipment(*control.equipmentSlot);
                co_return;
            }
            if (control.comboId)
            {
                co_await showChessComboOverview(ui, session_.content(), session_.state(), *control.comboId);
                co_return;
            }
            applyChessInspectorControl(characterInspector_, control);
            rebuild();
        };
        const auto treatment = control.action ? Treatment::Action : Treatment::Quiet;
        auto& target = button(std::format("character-control:{}", i), area, control.label, activate,
            { .tooltip = control.tooltip, .selected = control.selected, .treatment = treatment,
                .color = control.infoCard ? context : ink, .icon = control.icon });
        if (piece && control.equipmentSlot)
        {
            target.equipmentId = *control.equipmentSlot == 0 ? piece->weaponInstanceId : piece->armorInstanceId;
        }
        target.infoCard = std::move(control.infoCard);
        target.content = std::move(drawing);
    }
    UIRenderer::getInstance()->draw(content.drawing);
    addGlossary(content.glossaryMarks, std::format("character:{}:{}:{}", roleId, characterInspector_.section, characterInspector_.entry));
    const int bottom = inspector_.y + inspector_.h - 64;
    if (piece)
    {
        if (showTraining)
        {
            const int wins = session_.content().balance().talent(ChessTalentId::LateBloomer).evolutionWins;
            const auto label = !piece->lateBloomerChosen ? std::string("晚成培養")
                : piece->star == 4 ? std::string("已突破四星")
                : std::format("培養 {}/{}", std::min(piece->fightsWon, wins), wins);
            button("late-bloomer", { x + detailWidth + 12, bottom - 56, width - detailWidth - 12, 44 }, label, [this, id = piece->instanceId](UiFlow ui) -> UiTask<void>
                {
                    co_await train(ui, id);
                },
                { .tooltip = chessLateBloomerSelectionDescription(session_.content(), *piece), .enabled = !piece->lateBloomerChosen, .treatment = Treatment::Action });
        }
        const int price = ChessManagementRules::pieceValue(session_.state(), session_.content(), piece->roleId, piece->star);
        const int actionWidth = piece->deployed ? width - 136 : (width - 16) / 3;
        button("deployment", { x, bottom, actionWidth, 52 }, piece->deployed ? "下陣" : "上陣", [this](UiFlow ui)
            {
                deploy(ui);
            },
            { .treatment = Treatment::Action });
        if (!piece->deployed)
            button("replace", { x + actionWidth + 8, bottom, actionWidth, 52 }, "替換出戰", [this, id = piece->instanceId]
                {
                    replacementIncomingId_ = id;
                    press_.reset();
                    rebuild(std::format("piece:{}", rosterOrder_.deployed.front()));
                },
                { .enabled = observation_.deployedCount > 0, .treatment = Treatment::Action });
        const int sellX = piece->deployed ? x + width - 124 : x + 2 * (actionWidth + 8);
        button(std::format("sell:{}", piece->instanceId), { sellX, bottom, x + width - sellX, 52 }, std::format("出售 {}金", price), [this, id = piece->instanceId](UiFlow ui)
            {
                auto action = simpleAction(ChessActionType::SellChess);
                action.chessInstanceId = id;
                requestAction(ui, action, "棋子已出售，裝備已回到行囊");
            },
            { .tooltip = "再點一次出售，裝備回到行囊", .treatment = Treatment::Action });
        controls().back().confirmationLabel = std::format("確認 {}金", price);
    }
    else
    {
        const auto analysis = queryChessShopSlot(session_.state(), session_.content(), selection_.shopSlot);
        const bool favorite = Save::getInstance()->chessFavorites().contains(roleId);
        button("inspector-buy", { x + 116, bottom, width - 116, 52 }, std::format("購買 {} 金", analysis.goldCost), [this, slot = selection_.shopSlot](UiFlow ui)
            {
                buy(ui, slot);
            },
            { .tooltip = "購買此棋子", .enabled = analysis.purchaseError == ChessRuleErrorCode::None, .treatment = Treatment::Action });
        button(std::format("favorite:{}", roleId), { x + width - 108, y, 108, 36 },
            favorite ? "已收藏" : "收藏", [this, roleId]
            {
                Save::getInstance()->toggleChessFavorite(roleId);
                rebuild();
            },
            { .tooltip = favorite ? "取消收藏" : "收藏後在商店標記此棋子", .selected = favorite,
                .treatment = Treatment::Action, .color = favorite ? gold : ink,
                .icon = favorite ? Icon::BookmarkFilled : Icon::Bookmark, .iconSize = 20 });
        auto action = simpleAction(ChessActionType::AddBan);
        action.roleId = roleId;
        const auto error = ChessManagementRules::validate(session_.state(), session_.content(), action);
        auto& banControl = button(std::format("inspector-ban:{}", roleId), { x, bottom, 108, 52 }, "封禁", [this, roleId](UiFlow ui)
            {
                ban(ui, roleId);
            },
            { .tooltip = error == ChessRuleErrorCode::RoleAlreadyBanned ? "本局已封禁此角色" : error == ChessRuleErrorCode::BanLimitReached ? "封禁名額已滿；升級可增加名額" :
                                                                                                                                              "再點一次永久封禁",
                .enabled = error == ChessRuleErrorCode::None,
                .treatment = Treatment::Action });
        banControl.confirmationLabel = "確認封禁";
    }
}

void ChessPreparationScreen::prose(const std::vector<PanelTextSourceRow>& rows, UiRect frame)
{
    const auto layout = layoutPanelText(rows, frame.w, 19, true);
    std::vector<ChessTermMark> glossaryMarks;
    const int pageHeight = std::max(24, frame.h - 46);
    // Paginate by whole lines without truncating long equipment effects or shrinking text past readability.
    const auto pages = paginatePanelText(layout, pageHeight);
    textPage_ = std::clamp(textPage_, 0, static_cast<int>(pages.size()) - 1);
    for (const auto& row : pages[textPage_])
    {
        auto marks = drawChessTermLine(row, frame.x + row.indentPixels, frame.y + row.y, panelTextColor(row.tone));
        glossaryMarks.insert(glossaryMarks.end(), marks.begin(), marks.end());
    }
    addGlossary(glossaryMarks, std::format("prose:{}:{}", static_cast<int>(view_), neigongId_));
    if (pages.size() > 1)
    {
        button("text-prev", { frame.x, frame.y + frame.h - 44, 64, 44 }, "<", [this]
            {
                --textPage_;
                rebuild();
            },
            { .enabled = textPage_ > 0 });
        text(std::format("{}/{}", textPage_ + 1, pages.size()), frame.x + 78, frame.y + frame.h - 30, 18, muted);
        button("text-next", { frame.x + frame.w - 64, frame.y + frame.h - 44, 64, 44 }, ">", [this]
            {
                ++textPage_;
                rebuild();
            },
            { .enabled = textPage_ + 1 < static_cast<int>(pages.size()) });
    }
}

void ChessPreparationScreen::addGlossary(std::span<const ChessTermMark> marks, const std::string& key)
{
    for (const auto& mark : marks)
    {
        auto& term = addControl(*controls_, std::format("glossary:{}:{}:{}", key, mark.sourceRow, mark.sourceOffset),
            mark.frame, {}, chessGlossaryAction(*this, mark.frame, mark.topic));
        glossaryTargets_.push_back({mark.topic, &term});
    }
}

void ChessPreparationScreen::equipmentInspector()
{
    auto body = UiGeometry::inset(inspector_, 12);
    const auto equip = UiGeometry::takeBottom(body, 52);
    const auto identity = UiGeometry::takeTop(body, 76, 12);
    const int x = identity.x, y = identity.y, width = identity.w;
    text("裝備", x, y + 8, 24, gold);
    button("equipment-catalog", { x + width - 144, y - 4, 52, 44 }, "", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::OpenEquipmentMenu);
        },
        { .tooltip = "裝備圖鑑／神兵商店", .icon = Icon::More });
    const auto* target = rosterPiece(session_.state(), selection_.instanceId);
    if (target)
    {
        const auto* role = session_.content().role(target->roleId);
        image("head", role->HeadID, {x, y + 40, 40, 44});
        text("為" + role->Name + "選擇" + chessEquipmentTypeName(equipmentType_), x + 48, y + 54, 20, ink, width - 52);
    }
    else text("點選出戰或候補棋子，選擇持有人", x, y + 52, 20, muted, width);
    const auto filters = UiGeometry::takeTop(body, 44, 8);
    for (int type = 0; type < 2; ++type)
        button(std::format("gear-filter:{}", type), UiGeometry::gridCell(filters, type, 2, 1, { 8, 0 }), chessEquipmentTypeName(type), [this, type]
            {
                equipmentType_ = type;
                equipmentId_ = -1;
                listPage_ = 0;
                textPage_ = 0;
                rebuild();
            },
            { .selected = equipmentType_ == type });
    std::vector<const ChessEquipmentInstance*> inventory;
    for (const auto& [id, equipment] : session_.state().equipmentInventory)
        if (equipmentDefinition(session_.content(), equipment.itemId)->equipType == equipmentType_) inventory.push_back(&equipment);
    std::stable_sort(inventory.begin(), inventory.end(), [&](const auto* left, const auto* right) {
        const bool leftAvailable = left->assignedChessInstanceId < 0;
        const bool rightAvailable = right->assignedChessInstanceId < 0;
        if (leftAvailable != rightAvailable) return leftAvailable;
        return chessEquipmentMenuOrderLess({true, equipmentDefinition(session_.content(), left->itemId)->tier, left->itemId},
            {true, equipmentDefinition(session_.content(), right->itemId)->tier, right->itemId});
    });
    constexpr int columns = 3;
    constexpr int rows = 3;
    constexpr int pageSize = columns * rows;
    constexpr int gap = 6;
    // Keep the 9-item overview; compact cards still leave room for the overflow footer, replace hint, and equip button.
    constexpr int cellHeight = 52;
    const auto grid = UiGeometry::takeTop(body, rows * cellHeight + (rows - 1) * gap, 8);
    const auto pagination = UiGeometry::takeTop(body, 44, 12);
    const int pages = std::max(1, (static_cast<int>(inventory.size()) + pageSize - 1) / pageSize);
    listPage_ = std::clamp(listPage_, 0, pages - 1);
    const auto selected = std::ranges::find(inventory, equipmentId_, &ChessEquipmentInstance::instanceId);
    if (selected != inventory.end()) listPage_ = static_cast<int>(selected - inventory.begin()) / pageSize;
    else equipmentId_ = inventory.empty() ? -1 : inventory[listPage_ * pageSize]->instanceId;
    if (inventory.empty())
        text(std::format("尚無{}；可從關卡獎勵或神兵商店取得，再回到這裡裝備", chessEquipmentTypeName(equipmentType_)),
            x, grid.y + 16, 20, muted, width, 4);
    for (int slot = 0; slot < pageSize; ++slot)
    {
        const int index = listPage_ * pageSize + slot;
        if (index >= static_cast<int>(inventory.size())) break;
        const auto& equipment = *inventory[index];
        const auto* item = session_.content().item(equipment.itemId);
        const auto* definition = equipmentDefinition(session_.content(), equipment.itemId);
        const auto frame = UiGeometry::gridCell(grid, slot, columns, rows, { gap, gap });
        auto& equipmentControl = button(std::format("equipment:{}", equipment.instanceId), frame, { }, [this, id = equipment.instanceId]
            {
                equipmentId_ = id;
                textPage_ = 0;
                rebuild();
            },
            { .tooltip = item->name, .selected = equipmentId_ == equipment.instanceId, .treatment = Treatment::Surface });
        equipmentControl.equipmentId = equipment.instanceId;
        if (target && equipment.assignedChessInstanceId != target->instanceId)
        {
            equipmentControl.shortcut = [this, id = equipment.instanceId](UiFlow ui)
            {
                auto action = simpleAction(ChessActionType::Equip);
                action.equipmentInstanceId = id;
                action.targetChessInstanceId = selection_.instanceId;
                requestAction(ui, action, "已裝備");
            };
        }
        auto recording = UIRenderer::getInstance()->record(equipmentControl.content);
        image("item", item->id, {frame.x + 8, frame.y + 4, frame.w - 16, 28});
        text(item->name, frame.x + 4, frame.y + 34, 16, chessRewardTierColor(definition->tier), frame.w - 8);
        fill({ frame.x + 2, frame.y + 6, 2, frame.h - 12 }, chessRewardTierColor(definition->tier));
        if (equipment.assignedChessInstanceId >= 0)
            text("裝", frame.x + frame.w - 19, frame.y + 5, 16, equipmentContext);
    }
    if (pages > 1)
    {
        text(std::format("{}–{} / {} 件", listPage_ * pageSize + 1,
                 std::min((listPage_ + 1) * pageSize, static_cast<int>(inventory.size())), inventory.size()),
            x, pagination.y + 14, 17, muted);
        button("gear-prev", { x + width - 96, pagination.y, 44, 44 }, "", [this]
            {
                --listPage_;
                equipmentId_ = -1;
                rebuild();
            },
            { .tooltip = "上一頁裝備", .enabled = listPage_ > 0, .icon = Icon::Left });
        button("gear-next", { x + width - 44, pagination.y, 44, 44 }, "", [this]
            {
                ++listPage_;
                equipmentId_ = -1;
                rebuild();
            },
            { .tooltip = "下一頁裝備", .enabled = listPage_ + 1 < pages, .icon = Icon::Right });
    }
    else if (!inventory.empty())
        text(std::format("{} 件 · 選擇後按{}", inventory.size(), target ? "下方裝備" : "棋子以裝備"), x, pagination.y + 14, 17, muted, width);
    const auto* equipment = equipmentInstance(session_.state(), equipmentId_);
    if (equipment)
    {
        const auto details = UiGeometry::takeTop(body, 52, 4);
        const auto metadata = chessEquipmentMetadata(session_.content(), equipment->itemId);
        auto& effects = button("equipment-effects", details, { }, [this]
            {
                pinEquipment(equipmentId_);
            },
            { .tooltip = "完整效果與專屬加成" });
        effects.equipmentId = equipmentId_;
        const auto* wearer = rosterPiece(session_.state(), equipment->assignedChessInstanceId);
        {
            auto recording = UIRenderer::getInstance()->record(effects.content);
            text(metadata.name, x, details.y + 4, 20, chessRewardTierColor(metadata.tier), width - 36);
            icon(Icon::Right, { x + width - 24, details.y + 18, 16, 16 }, muted);
            if (wearer)
            {
                const auto* role = session_.content().role(wearer->roleId);
                icon(Icon::Link, { x, details.y + 30, 16, 16 }, muted);
                text(role->Name, x + 24, details.y + 30, 17, muted, width - 60);
            }
            else
            {
                icon(Icon::Bag, { x, details.y + 30, 16, 16 }, muted);
                text("行囊", x + 24, details.y + 30, 17, muted);
            }
        }
        if (target && body.h >= 20)
        {
            const int oldId = equipmentType_ == 0 ? target->weaponInstanceId : target->armorInstanceId;
            if (oldId >= 0 && oldId != equipmentId_)
                text("替下：" + chessItemDisplayName(session_.content(), session_.state().equipmentInventory.at(oldId).itemId),
                    x, std::min(body.y, equip.y - 22), 16, muted, width);
        }
        const bool equipped = wearer && target && wearer->instanceId == target->instanceId;
        button("equip", equip, equipped ? "已裝備" : target ? std::format("{}給{}", wearer ? "轉交" : "裝備", session_.content().role(target->roleId)->Name) :
                                                              "先選擇持有人",
            [this](UiFlow ui)
            {
                auto action = simpleAction(ChessActionType::Equip);
                action.equipmentInstanceId = equipmentId_;
                action.targetChessInstanceId = selection_.instanceId;
                requestAction(ui, action, "已裝備");
            },
            { .tooltip = equipped ? "" : wearer ? "轉交給所選棋子" :
                                                  "裝備給所選棋子",
                .enabled = target && !equipped,
                .treatment = Treatment::Action });
    }
}

void ChessPreparationScreen::informationInspector()
{
    const int x = inspector_.x + 12, y = inspector_.y + 12, width = inspector_.w - 24;
    const auto& cfg = session_.content().balance();
    std::string title;
    std::vector<PanelTextSourceRow> rows;
    const auto fact = [&](const std::string& label, const std::string& value, int top, Color color) {
        text(label, x, top, 17, muted, width / 2);
        text(value, x + width / 2, top, 19, color, width / 2);
    };
    const auto divider = [&](int top)
    {
        fill({ x, top, width, 1 }, ChessUiStyle::line);
    };
    if (information_ == "economy")
    {
        text("金幣與利息", x, y + 8, 22, gold, width - 88);
        text("目前金幣", x, y + 64, 18, muted);
        icon(Icon::Coin, {x, y + 90, 28, 28}, gold);
        text(std::to_string(observation_.money), x + 40, y + 86, 32, gold);
        divider(y + 134);
        text("利息", x, y + 154, 24, gold);
        fact("本輪利息", std::format("+{} 金", observation_.interestGold), y + 190, gold);
        fact("計算比例", std::format("{}% · 上限 {} 金", cfg.interestPercent, observation_.maximumInterestGold), y + 226, muted);
        if (observation_.nextInterestThreshold)
        {
            fact("下一檔存款", std::format("{} 金", *observation_.nextInterestThreshold), y + 262, gold);
            fact("還需保留", std::format("{} 金", *observation_.nextInterestThreshold - observation_.money), y + 298, context);
        }
        else text(cfg.interestPercent > 0 ? "已達利息上限" : "本難度不計利息", x, y + 266, 20, muted, width);
        divider(y + 336);
        text("預計勝利收入", x, y + 356, 24, gold);
        fact("基本獎勵", std::format("+{} 金", observation_.projectedBaseVictoryGold), y + 392, gold);
        fact("利息", std::format("+{} 金", observation_.interestGold), y + 428, gold);
        divider(y + 460);
        fact("合計", std::format("+{} 金", observation_.projectedVictoryIncome), y + 480, positive);
        return;
    }
    else if (information_ == "level")
    {
        const bool canLevel = observation_.level < cfg.maxLevel;
        const int buyBtnTop = inspector_.y + inspector_.h - 60;
        text("等級與經驗", x, y + 6, 22, gold, width - 88);
        text(std::format("等級 {}", observation_.level + 1), x, y + 52, 26, context);
        text(canLevel ? std::format("經驗 {} / {}", observation_.experience, observation_.experienceForNextLevel) : "已達最高等級",
            x, y + 88, 17, context, width);
        divider(y + 116);
        fact("出戰上限", std::format("{} + {} = {} 名", observation_.baseDeployment, observation_.deploymentBonus, observation_.maximumDeployment), y + 130, positive);
        if (canLevel)
        {
            const auto deployment = buildChessBuyExpDeploymentPreview(session_.state(), session_.content());
            fact("下一級出戰", std::format("{} 名", deployment.next.value_or(deployment.current)), y + 162, positive);
        }
        text("商店階級機率", x, y + 204, 22, gold);
        text("階級", x, y + 238, 17, muted);
        text("目前", x + 112, y + 238, 17, muted);
        text(canLevel ? "下一級" : "已滿級", x + 222, y + 238, 17, muted);
        const int tableTop = y + 266;
        const int availableHeight = (canLevel ? buyBtnTop - 8 : inspector_.y + inspector_.h - 12) - tableTop;
        const int rowStep = std::clamp(availableHeight / 5, 24, 32);
        for (int tier = 0; tier < 5; ++tier)
        {
            const auto color = chessPieceTierColor(tier + 1);
            const int top = tableTop + tier * rowStep;
            text(std::format("{}費", tier + 1), x, top, 18, color);
            text(std::format("{}%", cfg.shopWeights[observation_.level][tier]), x + 112, top, 18, color);
            text(canLevel ? std::format("{}%", cfg.shopWeights[observation_.level + 1][tier]) : "—", x + 222, top, 18, canLevel ? color : muted);
        }
        if (canLevel)
        {
            button("experience", { x, buyBtnTop, width, 48 }, std::format("{} 金 → +{} 經驗", cfg.buyExpCost, cfg.buyExpAmount), [this](UiFlow ui)
                {
                    requestAction(ui, simpleAction(ChessActionType::BuyExp), "已購買經驗");
                },
                { .tooltip = "購買經驗", .icon = Icon::Cultivation });
            controls().back().touchConfirmation = true;
        }
        return;
    }
    else if (information_ == "talent")
    {
        text("天賦 · " + observation_.talentName, x, y + 8, 22, gold, width - 88, 2);
        const auto presentation = buildChessTalentPresentation(cfg, observation_.talent);
        const bool shopUnlocked = ChessManagementRules::legendaryShopUnlocked(session_.state(), session_.content());
        const int shopSpace = shopUnlocked ? 64 : 0;
        const int height = inspector_.h - 150 - shopSpace;
        const auto pages = paginateChessTalentFacts(presentation, width, height, 18);
        textPage_ = std::clamp(textPage_, 0, static_cast<int>(pages.size()) - 1);
        const auto& page = pages[textPage_];
        drawChessTalentFactTable(page, x, y + 64, measureChessTalentFactTable(page, width, 18));
        const int bottom = inspector_.y + inspector_.h - 60 - shopSpace;
        button("talent-prev", { x, bottom, 44, 44 }, "", [this]
            {
                --textPage_;
                rebuild();
            },
            { .enabled = textPage_ > 0, .icon = Icon::Up });
        text(std::format("{} / {}", textPage_ + 1, pages.size()), x + 64, bottom + 12, 18, muted);
        button("talent-next", { x + width - 44, bottom, 44, 44 }, "", [this]
            {
                ++textPage_;
                rebuild();
            },
            { .enabled = textPage_ + 1 < static_cast<int>(pages.size()), .icon = Icon::Down });
        if (shopUnlocked)
            button("talent-shop", { x, inspector_.y + inspector_.h - 64, width, 52 }, "進入神兵商店", [this](UiFlow ui)
                {
                    return openMenu(ui, ChessContextMenuAction::BuyLegendaryEquipment);
                },
                { .tooltip = "購買傳說裝備", .treatment = Treatment::Action, .color = gold, .icon = Icon::Sword });
        return;
    }
    else
    {
        title = "難度";
        rows = paragraph(std::format("{}\n第 {} / {} 關\n出戰上限 {} 名\n候補容量 {} 名", chessDifficultyDisplayName(observation_.difficulty),
            observation_.fight + 1, cfg.totalFights, observation_.maximumDeployment, cfg.benchSize));
    }
    text(title, x, y + 8, 22, gold, width - 88, 2);
    prose(rows, {x, y + 76, width, inspector_.h - 160});
}

void ChessPreparationScreen::neigongInspector()
{
    const int x = inspector_.x + 12, y = inspector_.y + 12, width = inspector_.w - 24;
    std::vector<PanelTextSourceRow> rows;
    if (view_ == View::Neigongs)
    {
        text("已獲得內功", x, y + 8, 24, gold);
        std::vector<const NeigongDef*> owned;
        for (const auto& ng : session_.content().neigong())
            if (session_.state().obtainedNeigongIds.contains(ng.magicId)) owned.push_back(&ng);
        if (owned.empty()) text("尚未獲得內功", x, y + 80, 18, muted);
        const int pages = std::max(1, (static_cast<int>(owned.size()) + 5) / 6);
        listPage_ = std::clamp(listPage_, 0, pages - 1);
        for (int i = 0; i < 6 && listPage_ * 6 + i < static_cast<int>(owned.size()); ++i)
        {
            const auto& ng = *owned[listPage_ * 6 + i];
            UiRect frame{ x, y + 64 + i * 64, width, 56 };
            auto& neigong = button(std::format("neigong:{}", ng.magicId), frame, { }, [this, id = ng.magicId]
                {
                    navigate(View::Neigong, id);
                },
                { .tooltip = ng.name });
            auto recording = UIRenderer::getInstance()->record(neigong.content);
            image("item", ng.itemId, {frame.x + 6, frame.y + 4, 44, 46});
            text(ng.name, frame.x + 62, frame.y + 18, 18, chessRewardTierColor(ng.tier), width - 72);
        }
        button("neigong-page", { x, inspector_.y + inspector_.h - 60, width, 44 }, std::format("{} / {}  下一頁", listPage_ + 1, pages), [this, pages]
            {
                listPage_ = (listPage_ + 1) % pages;
                rebuild();
            },
            { .enabled = pages > 1 });
        return;
    }
    const auto ng = std::ranges::find(session_.content().neigong(), neigongId_, &NeigongDef::magicId);
    assert(ng != session_.content().neigong().end());
    text("內功詳情", x, y + 8, 24, gold);
    image("item", ng->itemId, {x, y + 64, 64, 64});
    text(ng->name, x + 78, y + 80, 22, chessRewardTierColor(ng->tier), width - 82, 2);
    rows = panelTextRowsForEffectDescription(describeGameplayEffects(ng->effects, EffectDescriptionStyle::Full));
    rows.insert(rows.begin(), {.text = "對所有成員自動生效", .spacingAfter = 12});
    prose(rows, {x, y + 152, width, inspector_.h - 180});
}

void ChessPreparationScreen::footer()
{
    const int warningHeight = observation_.deploymentOverflow > 0 ? 24 : 0;
    const int y = footer_.y + warningHeight + (footer_.h - warningHeight - 52) / 2;
    panel(footer_);
    if (warningHeight > 0)
        text("出戰加成已失效；恢復羈絆或減少出戰人數後即可開戰", footer_.x + 16, footer_.y + 4, 16, negative);
    constexpr int navigationWidth = 88;
    const auto slot = [x = footer_.x + 96, y](int index)
    {
        return UiRect{ x + index * (navigationWidth + 10), y + 4, navigationWidth, 44 };
    };
    const auto& readinessReason = observation_.deploymentReadinessReason;
    const bool ready = readinessReason.empty();
    button("expedition", slot(0), "遠征", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::ShowExpeditionChallenge);
        },
        { .tooltip = ready ? "遠征挑戰" : "遠征挑戰 · " + readinessReason, .enabled = ready, .icon = Icon::Expedition, .iconSize = 24 });
    button("equipment", slot(1), "包", [this]
        {
            navigate(View::Equipment);
        },
        { .tooltip = "裝備行囊", .icon = Icon::Bag, .iconSize = 24 });
    button("overview", slot(2), "鑑", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::OpenOverviewMenu);
        },
        { .tooltip = "圖鑑 · 羈絆、棋子、內功與效果", .icon = Icon::Catalog, .iconSize = 24 });
    button("offline", slot(3), "演", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::OpenOfflineBattle);
        },
        { .tooltip = ready ? "離線對戰" : "離線對戰 · " + readinessReason, .enabled = ready, .icon = Icon::Duel, .iconSize = 24 });
    button("reroll-enemy", slot(4), "改", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::RerollBattleSeed);
        },
        { .tooltip = "逆天改命：重抽下場敵軍，地圖可能不變", .icon = Icon::Dice, .iconSize = 24 });
    button("save", slot(5), "存", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::SaveProgress);
        },
        { .tooltip = "存檔", .icon = Icon::Save, .iconSize = 24 });
    button("load", slot(6), "讀", [this](UiFlow ui)
        {
            return openMenu(ui, ChessContextMenuAction::LoadProgress);
        },
        { .tooltip = "讀檔", .icon = Icon::Load, .iconSize = 24 });
    button("battle", { w_ - 304, y + 4, 176, 44 }, observation_.campaignComplete ? "已通關 · 遠征" : "進入戰鬥", [this](UiFlow ui)
        {
            return openMenu(ui, observation_.campaignComplete ? ChessContextMenuAction::ShowExpeditionChallenge : ChessContextMenuAction::EnterBattle);
        },
        { .tooltip = ready ? "使用目前陣容出戰" : readinessReason, .enabled = ready, .treatment = Treatment::Primary });
}

bool ChessPreparationScreen::guideAllows(const std::string& key) const
{
    if (key.starts_with("guide-")) return true;
    switch (guideStep_)
    {
    case 0: return key.starts_with("buy:") || key.starts_with("offer:");
    case 1: return key.starts_with("piece:") || key == "single-click"
        || key == "back" || key == "bench-prev" || key == "bench-next";
    case 2: return key == "refresh" || key == "lock";
    default: return false;
    }
}

void ChessPreparationScreen::guide()
{
    auto recording = UIRenderer::getInstance()->record(guide_->content);
    // Tutorial highlights real controls in management rather than building a separate demo board or dummy units.
    for (auto& control : controls())
        control.setEnabled(control.enabled() && guideAllows(control.key));
    const UiRect spotlight = guideStep_ == 1 ? UiRect{ team_.x, team_.y, team_.w, bench_.y + bench_.h - team_.y } : guideStep_ == 3 ? footer_ :
                                                                                                                                      shop_;
    const UiRect popup = guideStep_ == 1 ? shop_ : UiRect{ (w_ - 800) / 2, 154, 800, 242 };
    {
        // Cut out the live region being explained and dim the rest of the screen with the shared backdrop.
        fill({0, 0, w_, spotlight.y}, canvasScrim);
        fill({0, spotlight.y, spotlight.x, spotlight.h}, canvasScrim);
        fill({spotlight.x + spotlight.w, spotlight.y, w_ - spotlight.x - spotlight.w, spotlight.h}, canvasScrim);
        fill({0, spotlight.y + spotlight.h, w_, h_ - spotlight.y - spotlight.h}, canvasScrim);
        outline(spotlight, context, Spacing::panelCorner);
        outline({spotlight.x + 1, spotlight.y + 1, spotlight.w - 2, spotlight.h - 2}, context, Spacing::panelCorner);
        fill(popup, darkLabel, Spacing::panelCorner);
        outline(popup, gold, Spacing::panelCorner);
    }
    constexpr std::array titles{"點商店的金幣購買", "在出戰與候補之間移動", "刷新與鎖定商店", "準備好，就出戰"};
    constexpr std::array descriptions{
        "下方就是真正的商店；點肖像查看資料，點金幣價格直接購買\n有出戰空位時自動上陣，否則留在候補；這裡的操作會使用本局金幣",
        "單擊查看、雙擊移動；點候補列箭頭開啟單擊模式後，點棋子即可移動\n出戰或候補已滿時無法移入；先騰出目的地空位，再移動棋子",
        "刷新圖示旁的 $ 是花費；手機點兩下確認刷新；鎖頭亮起時，下一關保留這批棋子\n可以直接操作下方的真實按鈕，也可以按下一步繼續",
        "下方「包」開啟裝備行囊，「鑑」開啟圖鑑，「存」「讀」可存檔與讀檔\n手機長按圖示查看說明，放開不執行；右側「進入戰鬥」開始出戰，右上角可重看導覽" };
    text(titles[guideStep_], popup.x + 24, popup.y + 18, 24, gold);
    text(std::format("{} / 4", guideStep_ + 1), popup.x + popup.w - 118, popup.y + 22, 18, muted);
    button(*guide_, "guide-dismiss", { popup.x + popup.w - 52, popup.y + 10, 40, 40 }, "", [this]
        {
            finishGuide();
        },
        { .tooltip = "關閉教學" })
        .appearance->icon = Icon::Close;
    const auto layout = layoutPanelText(paragraph(descriptions[guideStep_]), popup.w - 48, 20);
    for (const auto& row : layout.lines)
        text(row.text, popup.x + 24 + row.indentPixels, popup.y + 56 + row.y, row.fontSize, ink);
    const int bottom = popup.y + popup.h - 52;
    button(*guide_, "guide-close", { popup.x + 16, bottom, 104, 40 }, "結束導覽", [this]
        {
            finishGuide();
        });
    button(*guide_, "guide-prev", { popup.x + popup.w - 280, bottom, 112, 40 }, "上一步", [this]
        {
            --guideStep_;
            rebuild();
        },
        { .enabled = guideStep_ > 0 });
    button(*guide_, "guide-next", { popup.x + popup.w - 152, bottom, 128, 40 }, guideStep_ == 3 ? "開始整備" : "下一步", [this]
        {
            if (guideStep_ == 3)
            {
                finishGuide();
            }
            else
            {
                ++guideStep_;
                rebuild();
            }
        },
        { .treatment = Treatment::Primary });
    // Frame real price, mode, and common action buttons directly so players can match explanations to actual controls.
    for (const auto& control : controls())
    {
        const bool marked = guideStep_ == 0 ? control.key.starts_with("buy:")
            : guideStep_ == 1 ? control.key == "single-click"
            : guideStep_ == 2 ? control.key == "refresh" || control.key == "lock"
            : control.key == "equipment" || control.key == "save" || control.key == "load" || control.key == "battle";
        if (marked)
            outline(control.bounds(), context, 4);
    }
}

void ChessPreparationScreen::finishGuide()
{
    guideStep_ = -1;
    clearPointerInteraction();
    auto settings = SystemSettings::getInstance()->snapshot();
    settings.preparationGuideSeen = true;
    SystemSettings::getInstance()->update(settings);
    rebuild("guide");
}

void ChessPreparationScreen::navigate(View view, int detailId, std::string information)
{
    if (view_ == view && view != View::Neigong
        && (view != View::Information || information_ == information)) { rebuild(); return; }
    history_.push({ view_, listPage_, textPage_, focusKey(), selection_, equipmentId_, equipmentType_, neigongId_, information_ });
    view_ = view;
    if (view == View::Neigong) neigongId_ = detailId;
    if (view == View::Information) information_ = std::move(information);
    listPage_ = 0;
    textPage_ = 0;
    rebuild();
}

void ChessPreparationScreen::back()
{
    if (replacementIncomingId_ >= 0)
    {
        replacementIncomingId_ = -1;
        press_.reset();
        rebuild();
        return;
    }
    if (view_ == View::Piece && characterInspector_.expanded)
    {
        characterInspector_.expanded = false;
        rebuild();
        return;
    }
    if (auto previous = history_.pop())
    {
        auto context = std::move(*previous);
        view_ = context.view;
        selection_ = context.selection;
        equipmentId_ = context.equipmentId;
        equipmentType_ = context.equipmentType;
        neigongId_ = context.neigongId;
        information_ = std::move(context.information);
        listPage_ = context.listPage;
        textPage_ = context.textPage;
        rebuild(std::move(context.focusKey));
        return;
    }
    else { view_ = View::Piece; textPage_ = 0; listPage_ = 0; }
    rebuild();
}

void ChessPreparationScreen::selectPiece(int id)
{
    selection_.selectPiece(id);
    characterInspector_ = {};
    if (view_ != View::Equipment) { view_ = View::Piece; history_.clear(); }
    rebuild();
}

void ChessPreparationScreen::selectShop(int slot)
{
    selection_.selectShop(slot, session_.state().shop[slot].roleId);
    characterInspector_ = {};
    view_ = View::Piece;
    history_.clear();
    rebuild();
}

void ChessPreparationScreen::pickEquipment(int type)
{
    assert(selection_.instanceId >= 0);
    navigate(View::Equipment);
    equipmentType_ = type;
    equipmentId_ = -1;
    listPage_ = 0;
    textPage_ = 0;
    rebuild();
}

void ChessPreparationScreen::ban(UiFlow &ui, int roleId)
{
    auto action = simpleAction(ChessActionType::AddBan);
    action.roleId = roleId;
    requestAction(ui, action, {});
}

UiTask<void> ChessPreparationScreen::openMenu(UiFlow ui, ChessContextMenuAction command)
{
    if (co_await controller_.openPreparationCommand(ui, command))
    {
        co_await complete(0);
    }
    rebuild();
}

void ChessPreparationScreen::requestAction(UiFlow &ui, ChessAction action, std::string message)
{
    PreparationAction request{std::move(action), std::move(message)};
    const auto result = controller_.submitGuiAction(ui, request.action);
    applyActionResult(request, result);
}

void ChessPreparationScreen::applyActionResult(const PreparationAction& command, const ChessActionResult& result)
{
    const auto previous = cardFrames();
    const auto& action = command.action;
    const auto& message = command.message;
    notice_ = result.accepted ? message : result.description;
    if (action.type == ChessActionType::SetDeployment || action.type == ChessActionType::BuyShopSlot)
    {
        if (result.error == ChessRuleErrorCode::BenchFull) notice_ = "候補已滿，請先騰出候補空位";
        if (result.error == ChessRuleErrorCode::DeploymentLimitExceeded) notice_ = "出戰已滿，請先讓出戰棋子下陣或提高出戰上限";
    }
    const auto* control = findControl(focusKey());
    noticeAnchor_ = control ? control->bounds() : inspector_;
    noticeUntil_ = Engine::getTicks() + (result.accepted ? 2600 : 5000);
    if (result.accepted)
    {
        std::erase_if(luckFeedback_, [](const auto& feedback) { return Engine::getTicks() >= feedback.until; });
        arrivalIds_.clear();
        arrivalMerged_ = false;
        for (const auto& event : result.events)
        {
            if (event.type == ChessSemanticEventType::LuckGranted)
            {
                std::erase_if(luckFeedback_, [&](const auto& feedback) { return feedback.instanceId == event.primaryId; });
                luckFeedback_.push_back({event.primaryId, event.value, Engine::getTicks() + 1800});
            }
            if (event.type == ChessSemanticEventType::LateBloomerEvolved)
                notice_ = std::format("{}突破四星！", session_.content().role(event.secondaryId)->Name);
            if (event.type == ChessSemanticEventType::ChessPurchased || event.type == ChessSemanticEventType::ChessMerged
                || event.type == ChessSemanticEventType::LateBloomerEvolved)
            {
                arrivalIds_.push_back(event.primaryId);
                if (event.type != ChessSemanticEventType::ChessPurchased) arrivalMerged_ = true;
            }
        }
        if (arrivalMerged_) playChessUpgradeSound();
        if (!arrivalIds_.empty()) arrivalUntil_ = Engine::getTicks() + 1500;
        rosterOrder_.applyFormationOrder(action);
    }
    rebuild();
    if (result.accepted && (action.type == ChessActionType::SetDeployment || action.type == ChessActionType::SetFormation
        || action.type == ChessActionType::SellChess))
        animateCardsFrom(previous);
    if (result.accepted && action.type == ChessActionType::RefreshShop && selection_.shopSlot >= 0)
    {
        selection_ = { };
        rebuild();
    }
    if (result.accepted && action.type == ChessActionType::BuyShopSlot)
    {
        assert(purchaseOrigin_);
        const auto [name, shopFrame] = *purchaseOrigin_;
        const auto destination = chessPreparationPurchaseDestination(session_.state(), result);
        assert(destination);
        selection_.selectPiece(*destination);
        view_ = View::Piece;
        history_.clear();
        const auto& actual = session_.state().roster.at(*destination);
        notice_ = std::format("{} {} {} · {}", arrivalMerged_ ? "合成完成" : "已招募", name, chessStars(actual.star), actual.deployed ? "出戰" : "候補");
        const auto& bench = rosterOrder_.bench;
        benchPage_ = actual.deployed ? 0 : static_cast<int>(std::ranges::find(bench, *destination) - bench.begin()) / 10;
        rebuild();
        auto origins = previous;
        if (!arrivalMerged_)
        {
            origins.emplace(*destination, shopFrame);
        }
        animateCardsFrom(origins);
    }
    purchaseOrigin_.reset();
}

void ChessPreparationScreen::buy(UiFlow &ui, int slot, ChessPurchaseDestination destination)
{
    const auto* offer = findControl(std::format("offer:{}:{}", slot, session_.state().shop[slot].roleId));
    assert(offer);
    const auto shopFrame = offer->bounds();
    const auto* role = session_.content().role(session_.state().shop[slot].roleId);
    assert(role);
    const auto name = role->Name;
    auto action = simpleAction(ChessActionType::BuyShopSlot);
    action.shopSlot = slot;
    action.purchaseDestination = destination;
    purchaseOrigin_ = std::pair{name, shopFrame};
    requestAction(ui, action, "已招募 " + name);
}

void ChessPreparationScreen::deploy(UiFlow &ui)
{
    const auto& piece = session_.state().roster.at(selection_.instanceId);
    const auto action = chessPreparationDeployment(session_.state(), piece.instanceId);
    requestAction(ui, action, piece.deployed ? "棋子已撤回候補" : "棋子已上陣");
}

void ChessPreparationScreen::draw()
{
    UIRenderer::getInstance()->draw(content_);
}

void ChessPreparationScreen::layout()
{
    const bool moving = std::ranges::any_of(cardMotions_,
        [](const auto& entry)
        {
            return entry.second.active(Engine::getTicks());
        });
    for (auto& control : controls())
    {
        const auto& key = control.key;
        control.setVisible(!(moving && (key.starts_with("piece:") || key.starts_with("piece-gear:"))));
    }
}

ChessPreparationScreen::Control& ChessPreparationScreen::addControl(UiFocusGroup& parent, std::string key, UiRect frame,
    std::string tooltip, UiAction action)
{
    auto& control = *parent.addChild<Control>(*this);
    control.key = std::move(key);
    control.setFrame(frame);
    control.tooltip = std::move(tooltip);
    control.onClick([this, key = control.key, action = std::move(action)](UiFlow ui)
        {
            return activateControl(std::move(ui), key, action);
        });
    return control;
}

Widget::PointerResult ChessPreparationScreen::Control::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        screen.avatarDrag_.reset();
        return PointerResult::Ignored;
    }
    screen.touchInput_ = event.source == PointerSource::Touch || GameUtil::isMobileDevice();
    if (screen.touchInput_ && event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
    {
        bindPreview();
    }
    if (avatarSource && screen.guideStep_ < 0 && screen.replacementIncomingId_ < 0)
    {
        const auto result = screen.dragAvatar(event, *avatarSource);
        if (result != PointerResult::Ignored) return result;
    }
    const bool preview = screen.touchInput_ && (!tooltip.empty() || !tooltipRows.empty() || infoCard || equipmentId >= 0);
    if (shortcut || preview || screen.press_.pressed() == key)
    {
        UiPressTarget target;
        if (inSideUi(event.uiPosition))
        {
            target.key = key;
            target.longPressPreview = preview;
            if (shortcut)
            {
                target.shortcutIdentity = key;
                if (key.starts_with("piece:") && screen.session_.state().roster.at(std::stoi(key.substr(6))).deployed)
                {
                    target.shortcutIdentity += ":deployed";
                }
                target.singleClickShortcut = screen.singleClickMovement_ && key.starts_with("piece:");
            }
        }
        const auto press = screen.press_.process(event, target, Engine::getTicks(), GameUtil::isMobileDevice());
        if (press.action == UiPressResult::Shortcut)
        {
            screen.confirmation_.reset();
            screen.touchHint_.clear();
            activate(shortcut);
            return PointerResult::Handled;
        }
        if (press.action == UiPressResult::PreviewReleased)
        {
            screen.dismissEquipmentPopover();
            return PointerResult::Handled;
        }
    }
    else if (event.phase == PointerPhase::ButtonDown)
    {
        screen.press_.reset();
    }
    return PointerResult::Ignored;
}

Widget::PointerResult ChessPreparationScreen::dragAvatar(const PointerEvent& event, AvatarSource source)
{
    if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
    {
        avatarDrag_ = AvatarDrag{source, event.uiPosition, event.uiPosition};
        return PointerResult::Ignored;
    }
    if (!avatarDrag_ || (event.phase != PointerPhase::Motion && event.phase != PointerPhase::ButtonUp))
        return PointerResult::Ignored;

    auto& drag = *avatarDrag_;
    drag.position = event.uiPosition;
    drag.insidePresent = event.insidePresent;
    if (!drag.active)
    {
        if (press_.previewVisible(Engine::getTicks()))
        {
            avatarDrag_.reset();
            return PointerResult::Ignored;
        }
        constexpr float threshold = 8;
        const float dx = drag.position.x - drag.start.x;
        const float dy = drag.position.y - drag.start.y;
        if (dx * dx + dy * dy < threshold * threshold)
        {
            if (event.phase == PointerPhase::ButtonUp) avatarDrag_.reset();
            return PointerResult::Ignored;
        }
        press_.reset();
        confirmation_.reset();
        touchHint_.clear();
        clearPreview();
        drag.active = true;
    }

    if (event.phase == PointerPhase::ButtonUp)
    {
        const auto drop = avatarDropAt(drag);
        avatarDrag_.reset();
        if (drop)
        {
            activate([this, source, drop = *drop](UiFlow ui)
                {
                    dropAvatar(ui, source, drop);
                });
        }
    }
    return PointerResult::Handled;
}

std::optional<ChessPreparationScreen::AvatarDrop> ChessPreparationScreen::avatarDropAt(const AvatarDrag& drag) const
{
    if (!drag.insidePresent) return std::nullopt;
    if (drag.source.kind != AvatarSource::Kind::Bench && benchDropArea_.contains(drag.position))
        return AvatarDrop{AvatarDrop::Kind::Bench, benchDropArea_};
    if (drag.source.kind != AvatarSource::Kind::Lineup && lineupDropArea_.contains(drag.position))
        return AvatarDrop{AvatarDrop::Kind::Lineup, lineupDropArea_};
    if (drag.source.kind == AvatarSource::Kind::Lineup)
    {
        const auto slot = std::ranges::find_if(lineupSlots_, [&](UiRect frame) { return frame.contains(drag.position); });
        if (slot != lineupSlots_.end())
        {
            const int index = static_cast<int>(slot - lineupSlots_.begin());
            const auto& deployed = rosterOrder_.deployed;
            if (deployed[std::min(index, static_cast<int>(deployed.size()) - 1)] != drag.source.id)
                return AvatarDrop{AvatarDrop::Kind::Reorder, *slot, index};
        }
    }
    return std::nullopt;
}

void ChessPreparationScreen::dropAvatar(UiFlow& ui, AvatarSource source, const AvatarDrop& drop)
{
    if (source.kind == AvatarSource::Kind::Shop)
    {
        buy(ui, source.id, drop.kind == AvatarDrop::Kind::Bench
            ? ChessPurchaseDestination::Bench : ChessPurchaseDestination::Lineup);
        return;
    }
    if (drop.kind != AvatarDrop::Kind::Reorder)
    {
        selection_.selectPiece(source.id);
        characterInspector_ = { };
        deploy(ui);
        return;
    }
    if (auto action = rosterOrder_.reorder(session_.state(), source.id, drop.slot))
        requestAction(ui, std::move(*action), "出戰順序已更新");
}

void ChessPreparationScreen::drawAvatarDrag()
{
    const auto& drag = *avatarDrag_;
    if (const auto drop = avatarDropAt(drag))
    {
        const auto frame = drop->frame;
        outline(frame, focusLine, Spacing::controlCorner);
    }
    constexpr int size = 60;
    const UiRect frame{
        std::clamp(static_cast<int>(drag.position.x) - size / 2, 0, w_ - size),
        std::clamp(static_cast<int>(drag.position.y) - size / 2, 0, h_ - size), size, size };
    tooltipSurface(frame);
    asset("head", drag.source.headId, UiGeometry::inset(frame, 4), true);
}

void ChessPreparationScreen::Control::bindPreview()
{
    auto delay = std::chrono::milliseconds(325);
    if (screen.touchInput_ && !screen.hasKeyboardFocus())
    {
        delay = std::chrono::milliseconds(350);
    }
    else if (equipmentId >= 0)
    {
        delay = std::chrono::milliseconds(175);
    }
    onHover([screen = &screen, key = key]
        {
            screen->previewControl(key);
        },
        { .delay = delay });
}

ChessPreparationScreen::Control* ChessPreparationScreen::findControl(const std::string& key) const
{
    for (const auto* group : { controls_, static_cast<UiFocusGroup*>(guide_) })
    {
        for (const auto& child : group->getChilds())
        {
            auto& control = static_cast<Control&>(*child);
            if (control.key == key)
            {
                return &control;
            }
        }
    }
    return nullptr;
}

std::string ChessPreparationScreen::focusKey()
{
    auto* group = focusedChild() == guide_ ? guide_ : controls_;
    auto* focused = group->focusedChild();
    return focused ? static_cast<Control*>(focused)->key : std::string{ };
}

UiTask<void> ChessPreparationScreen::activateControl(UiFlow ui, const std::string& key, const UiAction& action)
{
    equipmentPopover_->hide();
    confirmation_.cancelUnless(key);
    if (confirmation_.armedKey.empty()) touchHint_.clear();
    const auto* found = findControl(key);
    if (!found || !found->enabled() || !action)
    {
        return boost::cobalt::noop{ };
    }
    const bool touch = touchInput_ && !hasKeyboardFocus();
    if (((touch && found->touchConfirmation) || !found->confirmationLabel.empty()) && !confirmation_.confirm(key))
    {
        touchHint_ = found->confirmationLabel.empty() ? "再點一次確認" : "";
        rebuild();
        return boost::cobalt::noop{ };
    }
    confirmation_.reset();
    touchHint_.clear();
    return action(std::move(ui));
}

Widget::PointerResult ChessPreparationScreen::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        clearPointerInteraction();
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::ButtonDown)
    {
        confirmation_.reset();
        touchHint_.clear();
    }
    touchInput_ = event.source == PointerSource::Touch || GameUtil::isMobileDevice();
    if (!popoverShield_->getVisible() && event.phase == PointerPhase::Wheel && view_ == View::Piece
        && characterInspector_.expanded && inspector_.contains(event.uiPosition))
    {
        Widget::activate([this, step = event.wheel.y > 0 ? -1 : 1]
            {
                characterInspector_.page += step;
                rebuild();
            });
        return PointerResult::Handled;
    }
    return PointerResult::Ignored;
}

void ChessPreparationScreen::clearPointerInteraction()
{
    tooltip_.reset();
    avatarDrag_.reset();
    press_.cancelPress();
    confirmation_.reset();
    touchHint_.clear();
}

bool ChessPreparationScreen::onNavigate(UiNavigation navigation)
{
    if (navigation.repeated)
        return true;
    if (view_ == View::Piece && characterInspector_.expanded &&
        (navigation.action == UiNavigation::PageUp || navigation.action == UiNavigation::PageDown))
    {
        Widget::activate([this, step = navigation.step()]
            {
                characterInspector_.page += step;
                rebuild();
            });
        return true;
    }
    return false;
}

UiTask<void> ChessPreparationScreen::dismiss()
{
    if (equipmentPopover_->getVisible())
    {
        dismissEquipmentPopover();
    }
    else if (replacementIncomingId_ >= 0)
    {
        back();
    }
    else if (guideStep_ >= 0)
        finishGuide();
    else if (!confirmation_.armedKey.empty())
    {
        confirmation_.reset();
        touchHint_.clear();
        rebuild();
    }
    else if (view_ == View::Piece && !characterInspector_.expanded)
        co_await complete(0);
    else
        back();
}

void ChessPreparationScreen::pinEquipment(int equipmentId)
{
    tooltip_.reset();
    equipmentPopover_->show(equipmentId, true);
    popoverShield_->setVisible(true);
    equipmentPopover_->body->focus();
}

void ChessPreparationScreen::dismissEquipmentPopover()
{
    tooltip_.reset();
    dismissedPopoverId_ = equipmentPopover_->getVisible() ? equipmentPopover_->equipmentId : -1;
    equipmentPopover_->hide();
    popoverShield_->setVisible(false);
    controls_->focus();
}

void ChessPreparationScreen::clearPreview()
{
    tooltip_.reset();
    if (popoverShield_->getVisible())
    {
        return;
    }
    equipmentPopover_->hide();
    dismissedPopoverId_ = -1;
}

void ChessPreparationScreen::drawActionFeedback()
{
    const bool confirming = !touchHint_.empty();
    if (!confirming && (notice_.empty() || Engine::getTicks() >= noticeUntil_)) return;
    UiRect anchor = noticeAnchor_;
    if (confirming)
    {
        const auto* control = findControl(confirmation_.armedKey);
        if (!control)
            return; // After rebuilding the preview, the original action may no longer be on this page.
        anchor = control->bounds();
    }
    const auto& message = confirming ? touchHint_ : notice_;
    const int width = std::min(360, Font::getTextDrawSize(message) * 8 + 24);
    const auto rows = wrapDisplayText(message, (width - 24) / 8, true);
    const int height = static_cast<int>(rows.size()) * 20 + 16;
    const auto frame = UiGeometry::placeNear(anchor, { width, height }, { 16, 80, w_ - 32, h_ - 88 },
        UiGeometry::Side::Above, UiGeometry::Alignment::Center);
    // Place feedback next to the source action; success toasts fade quickly while touch two-tap confirmations stay until resolved.
    const double opacity = confirming ? 1.0 : std::clamp((noticeUntil_ - Engine::getTicks()) / 450.0, 0.0, 1.0);
    fill(frame, { 29, 26, 23, static_cast<uint8_t>(246 * opacity) }, 5);
    const Color color{gold.r, gold.g, gold.b, static_cast<uint8_t>(255 * opacity)};
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        Font::getInstance()->draw(rows[i], 16, frame.x + 12, frame.y + 8 + i * 20, color);
}

void ChessPreparationScreen::showTooltip(const Control& control)
{
    if (control.infoCard)
    {
        tooltip_ = Tooltip{ .frame = control.bounds(), .card = control.infoCard };
        return;
    }
    auto rows = control.tooltipRows.empty() ? std::vector<PanelTextSourceRow>{ { .text = control.tooltip } } :
                                                    control.tooltipRows;
    int textWidth = 0;
    for (auto& row : rows)
    {
        textWidth = std::max(textWidth, Font::getTextDrawSize(row.text) * 8);
        if (row.terms.empty() && row.glossary.text.empty()) row.terms = chessEffectTerms(row.text);
    }
    const int width = std::clamp(textWidth + 24, 80, std::min(480, w_ - 40));
    auto layout = layoutPanelText(rows, width - 24, 16, true);
    const int height = layout.height + 20;
    const auto frame = UiGeometry::placeNear(control.bounds(), { width, height }, { 20, 8, w_ - 40, h_ - 16 },
        control.tooltipBelow ? UiGeometry::Side::Below : UiGeometry::Side::Above);
    tooltip_ = Tooltip{ frame, std::move(layout) };
}

void ChessPreparationScreen::previewControl(const std::string& key)
{
    const bool touch = touchInput_ && !hasKeyboardFocus();
    if (guideStep_ >= 0 || popoverShield_->getVisible() || (avatarDrag_ && avatarDrag_->active)
        || (touch && (!press_.canPreview() || press_.previewTarget() != key)))
    {
        return;
    }
    tooltip_.reset();
    const auto* control = findControl(key);
    assert(control);
    const int equipmentId = control->equipmentId;
    if (equipmentId != dismissedPopoverId_)
    {
        dismissedPopoverId_ = -1;
    }
    if (equipmentId < 0 || equipmentPopover_->equipmentId != equipmentId)
    {
        equipmentPopover_->hide();
    }
    if ((equipmentId >= 0 && equipmentId == dismissedPopoverId_)
        || (equipmentId < 0 && control->tooltip.empty() && control->tooltipRows.empty() && !control->infoCard))
    {
        return;
    }
    if (equipmentId >= 0 && equipmentPopover_->getVisible() && equipmentPopover_->equipmentId == equipmentId)
    {
        return;
    }
    equipmentPopover_->hide();
    if (equipmentId >= 0)
        equipmentPopover_->show(equipmentId);
    else
        showTooltip(*control);
}

void ChessPreparationScreen::drawTopmostOverlay()
{
    if (!isInputOwner())
    {
        return;
    }
    drawActionFeedback();
    if (guideStep_ >= 0)
    {
        return;
    }
    if (avatarDrag_ && avatarDrag_->active)
    {
        drawAvatarDrag();
        return;
    }
    const auto& targets = popoverShield_->getVisible() ? equipmentPopover_->targets : glossaryTargets_;
    for (const auto& target : targets)
        drawChessTermFocus(*target.control);
    auto& pointer = PointerInput::instance();
    if ((usesKeyboardFocus() || pointer.hasMouseHover()) &&
        drawChessTermPreview(targets, hoverTarget(pointer.logicalPointerUiPosition())))
        return;
    if (!tooltip_)
    {
        return;
    }
    const auto &[frame, layout, card] = *tooltip_;
    if (card)
    {
        drawChessInfoPreview(*card, frame);
        return;
    }
    tooltipSurface(frame);
    for (const auto& row : layout.lines)
        drawChessTermLine(row, frame.x + 12 + row.indentPixels, frame.y + 10 + row.y, panelTextColor(row.tone));
}

UiTask<void> ChessPreparationScreen::train(UiFlow ui, int instanceId)
{
    const auto &piece = session_.state().roster.at(instanceId);
    const auto name = session_.content().role(piece.roleId)->Name;
    if (co_await runChessChoiceMenu(ui, std::format("確認培養「{}」", name), {"確定培養", "取消"},
                                    ChessChoiceStyle::Confirmation, nullptr,
                                    chessLateBloomerSelectionDescription(session_.content(), piece)) == 0)
    {
        auto action = simpleAction(ChessActionType::ChooseLateBloomer);
        action.chessInstanceId = instanceId;
        requestAction(ui, action, std::format("已選定{}，出戰勝場會累積培養進度", name));
    }
}

} // namespace KysChess
