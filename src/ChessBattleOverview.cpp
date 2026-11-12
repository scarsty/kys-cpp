#include "UiFlow.h"
#include "ChessBattleOverview.h"

#include "Audio.h"
#include "ChessBattleOverviewLayout.h"
#include "ChessEftIds.h"
#include "ChessGameSession.h"
#include "ChessGuiBattleFlow.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessPresentationHelpers.h"
#include "ChessPvp.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "ScenePreloader.h"
#include "SystemSettings.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include "battle/BattleCombatIntent.h"

#include <array>
#include <chrono>
#include <format>
#include <set>

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;
namespace Layout = ChessBattleOverviewLayout;

bool contains(SDL_Rect frame, SDL_FPoint point)
{
    return point.x >= frame.x && point.x < frame.x + frame.w
        && point.y >= frame.y && point.y < frame.y + frame.h;
}

using ScenePreloader::TextureLoadBatch;

bool loadedAsset(const std::string& group, int id, SDL_Rect frame)
{
    const auto* texture = TextureManager::getInstance()->findTexture(group, id);
    if (!texture || !texture->loaded || !texture->tex[0]) return false;
    asset(group, id, frame);
    return true;
}

class BattleOverview : public UiScreen<int>
{
public:
  UiTask<void> load(UiFlow ui);
  UiTask<void> showCombo(UiFlow ui, int side, int comboId);

public:
    explicit BattleOverview(const ChessGameSession& session)
        : session_(session), analysis_(analyzePreparedChessBattle(*session.state().preparedBattle,
              session.content(), session.state().options.battleFrameLimit))
    {
        assert(analysis_.combatInitialized);
        setSize(1280, 720);
        for (const auto& unit : analysis_.units) teams_[unit.team].push_back(&unit);
        for (const auto& team : teams_) assert(team.size() <= Layout::maximumUnits);
        prepareLoads();
        onOpen([this](UiFlow ui) { return load(std::move(ui)); });
        onClick(*this, ui::co_invoke([this](UiFlow) -> UiTask<void>
                           {
                               if (ready_ && tapAnywhereEnabled())
                               {
                                   co_await complete(0);
                               }
                           }));
        onDismiss(ui::co_invoke([this](UiFlow) -> UiTask<void> {
            pinned_.reset();
            select({});
            co_return;
        }));
    }

    void draw() override
    {
        Engine::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
        panel(16, 16, 1248, 52);
        label("戰前總覽", 24, 32, 29, gold, 180);
        label(analysis_.identity.chosenMapName, 18, 230, 33, muted, 500);
        label("開戰屬性 · 已計入羈絆、內功與裝備", 16, 822, 34, context, 420);
        drawTeam(0);
        drawTeam(1);
        drawDetails();
        panel(16, 652, 1248, 60);
        // 左下角留給網頁與手機的平台按鈕。
        constexpr int statusX = 96;
        constexpr int statusWidth = 876;
        if (!ready_)
        {
            label("正在載入戰鬥 · 請稍候", Type::pageTitle, statusX, 657, context, statusWidth);
            label(std::format("{} · 載入進度 {}%", loads_.complete() ? "資源已就緒" : loads_.currentLabel(),
                    static_cast<int>(loads_.fraction() * 100)),
                Type::metadata, statusX, 685, ink, statusWidth);
            Engine::getInstance()->fillColor(activeFill, statusX, 705, statusWidth, 3);
            Engine::getInstance()->fillColor(context, statusX, 705,
                static_cast<int>(statusWidth * loads_.fraction()), 3);
        }
        else
            label(tapAnywhereEnabled() ? "點擊空白處繼續 · 方向鍵／Tab 選擇 · Enter 操作焦點項目" : "懸停預覽 · 點擊固定／展開 · 方向鍵／Tab 選擇 · Enter 操作", 17, statusX, 675, muted, statusWidth);
        auto proceedState = proceed_ ? proceed_->interaction() : ControlState{ };
        proceedState.disabled = !ready_;
        proceedState.primary = ready_;
        controlSurface(Layout::proceed, proceedState);
        controlLabel(Layout::proceed,
                     ready_ ? (session_.state().options.positionSwapEnabled ? "進入佈陣" : "開始戰鬥") : "準備中…",
                     Type::sectionTitle, ready_ ? darkLabel : context);
        if (auto* focused = focusedChild(); focused && focused != proceed_ && focused->hasKeyboardFocus())
        {
            const auto frame = focused->bounds();
            Engine::getInstance()->drawRoundedRect(focusLine, frame.x, frame.y, frame.w, frame.h, Spacing::controlCorner);
        }
    }

    void layout() override
    {
        if (laidOutRevision_ == revision_)
            return;
        const auto focusFrame = focusedChild() ? std::optional{ focusedChild()->bounds() } : std::nullopt;
        laidOutRevision_ = revision_;
        clearChilds();
        proceed_ = nullptr;
        controls_.clear();
        if (!ready_)
        {
            return;
        }
        for (int side = 0; side < 2; ++side)
        {
            for (int row = 0; row < teams_[side].size(); ++row)
            {
                controls_.push_back({ Layout::row(side, row), Target{ Kind::Unit, side, row }, { } });
                for (int slot = 0; slot < 2; ++slot)
                {
                    const auto& unit = *teams_[side][row];
                    if ((slot == 0 ? unit.weaponItemId : unit.armorItemId) >= 0)
                    {
                        controls_.push_back({ Layout::equipment(side, row, slot), Target{ Kind::Equipment, side, row, slot }, { } });
                    }
                }
            }
            const auto& combos = synergies(side);
            const int start = synergyPage_[side] * Layout::synergiesPerPage;
            for (int i = 0; i < Layout::synergiesPerPage && start + i < combos.size(); ++i)
            {
                controls_.push_back({ Layout::synergy(side, i), Target{ Kind::Combo, side, start + i }, { } });
            }
            if (combos.size() > Layout::synergiesPerPage)
            {
                controls_.push_back({{Layout::team(side).x + 574, Layout::synergyTop, 30, 48},
                                     {},
                                     ui::co_invoke([this, side, count = combos.size()](UiFlow ui) -> UiTask<void> {
                                         synergyPage_[side] =
                                             (synergyPage_[side] + 1) %
                                             ((count + Layout::synergiesPerPage - 1) / Layout::synergiesPerPage);
                                         ++revision_;

                                         co_return;
                                     })});
            }
        }
        if (pinned_)
        {
            controls_.push_back({{28, 611, 150, 30}, {}, ui::co_invoke([this](UiFlow ui) -> UiTask<void> {
                                     pinned_.reset();
                                     ++revision_;

                                     co_return;
                                 })});
        }
        if (detailLines_.size() > 3)
        {
            controls_.push_back({{1196, 547, 40, 36}, {}, ui::co_invoke([this](UiFlow ui) -> UiTask<void> {
                                     changeDetailPage(-1);

                                     co_return;
                                 })});
            controls_.push_back({{1196, 607, 40, 36}, {}, ui::co_invoke([this](UiFlow ui) -> UiTask<void> {
                                     changeDetailPage(1);

                                     co_return;
                                 })});
        }
        controls_.push_back({ Layout::proceed, { }, ui::co_invoke([this](UiFlow ui) -> UiTask<void>
                                                        {
                                                            co_await complete(0);

                                                            co_return;
                                                        }) });
        for (const auto& control : controls_)
        {
            auto* region = addChild<UiRegion>();
            region->setFrame(control.frame);
            if (control.target)
            {
                const auto target = *control.target;
                onHover(*region, ui::co_invoke([this, target](UiFlow) -> UiTask<void>
                                     {
                                         if (!pinned_)
                                         {
                                             select(target);
                                         }
                                         co_return;
                                     }));
                onClick(*region, [this, target](UiFlow ui)
                    {
                        return activateTarget(std::move(ui), target);
                    });
            }
            else
            {
                onClick(*region, control.activate);
            }
            if (focusFrame && SDL_RectsEqual(&control.frame, &*focusFrame))
            {
                region->focus();
            }
            proceed_ = region;
        }
        if (!focusedChild())
        {
            proceed_->focus();
        }
    }
    std::uint64_t controlLayoutRevision() const override
    {
        return revision_;
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (!ready_)
            return true;
        if (navigation.action == UiNavigation::PageUp || navigation.action == UiNavigation::PageDown)
        {
            changeDetailPage(navigation.step());
            return true;
        }
        return navigateFocus(navigation);
    }

private:
    enum class Kind { Unit, Equipment, Combo };
    struct Target
    {
        Kind kind{};
        int side{};
        int index{};
        int slot{};
        bool operator==(const Target&) const = default;
    };
    struct Control
    {
        SDL_Rect frame{};
        std::optional<Target> target;
        UiAction activate;
    };
    const ChessGameSession& session_;
    ChessPreparedBattleAnalysis analysis_;
    std::array<std::vector<const ChessPreparedBattleUnitAnalysis*>, 2> teams_;
    std::array<int, 2> synergyPage_{};
    ScenePreloader::LoadQueue loads_;
    bool ready_{ };
    std::uint64_t revision_{ };
    std::optional<std::uint64_t> laidOutRevision_;
    std::vector<Control> controls_;
    UiRegion* proceed_{ };
    std::optional<Target> selected_;
    std::optional<Target> pinned_;
    int detailPage_{};
    std::string detailTitle_;
    std::string detailContext_;
    std::vector<std::string> detailLines_;

    bool tapAnywhereEnabled() const { return SystemSettings::getInstance()->data().preBattleTapAnywhere; }

    const std::vector<ChessComboMetadata>& synergies(int side) const
    {
        return side == 0 ? analysis_.allySynergies : analysis_.enemySynergies;
    }

    void prepareLoads()
    {
        std::set<std::pair<std::string, int>> portraits;
        std::set<std::string> groups;
        for (const auto& unit : analysis_.units)
        {
            portraits.emplace("head", unit.headId);
            if (unit.weaponItemId >= 0) portraits.emplace("item", unit.weaponItemId);
            if (unit.armorItemId >= 0) portraits.emplace("item", unit.armorItemId);
            groups.insert(std::format("fight/fight{:03}", unit.headId));
        }
        for (int side = 0; side < 2; ++side)
            for (const auto& combo : synergies(side))
            {
                const auto definition = std::ranges::find(session_.content().combos(), combo.comboId, &ComboDef::id);
                assert(definition != session_.content().combos().end());
                portraits.emplace("chess-synergies", definition->iconId);
            }
        for (const auto& [group, id] : portraits) textureLoad("棋子與裝備圖示", group, id);
        for (const int effect : analysis_.presentationAssets.effectIds)
            if (effect >= 0) groups.insert(std::format("eft/eft{:03}", effect));
        for (const auto effect : EFT_ALL) groups.insert(std::format("eft/eft{:03}", std::to_underlying(effect)));
        for (const auto& path : groups) textureGroupLoad(path.starts_with("fight/") ? "棋子動作" : "武學特效", path);
        const auto map = session_.content().battleMaps().find(analysis_.identity.chosenMapId);
        assert(map != session_.content().battleMaps().end());
        const int battlefield = session_.state().preparedBattle->layout == PreparedChessBattleLayout::PvpArena
            ? ChessPvpMapLayout::BattlefieldId : map->second.battlefieldId;
        loads_.add("戰場地形", [battlefield, batch = std::optional<TextureLoadBatch>{}]() mutable {
            if (!batch)
            {
                std::vector<TextureWarpper*> textures;
                for (const auto& [group, id] : ScenePreloader::battlefieldAssets(battlefield))
                    textures.push_back(TextureManager::getInstance()->getTexture(group, id));
                batch.emplace(std::move(textures));
                return batch->progress();
            }
            return batch->advance();
        });
        audioLoad("戰場音樂", map->second.musicId, {}, {});
        for (const int id : analysis_.presentationAssets.attackSoundIds)
            audioLoad("攻擊音效", -1, {id}, {});
        for (const int id : analysis_.presentationAssets.effectIds)
            audioLoad("武學音效", -1, {}, {id});
    }

    void textureLoad(const std::string& title, const std::string& group, int id)
    {
        loads_.addTexture(title, group, id);
    }

    void textureGroupLoad(const std::string& title, const std::string& path)
    {
        loads_.addTextureGroup(title, path);
    }

    void audioLoad(const std::string& title, int music, std::vector<int> attacks, std::vector<int> effects)
    {
        const bool cached = Audio::getInstance()->isBattleAudioPreloaded(music, attacks, effects);
        loads_.add(title, [music, attacks = std::move(attacks), effects = std::move(effects)] {
            Audio::getInstance()->preloadBattleAudio(music, attacks, effects);
            return ScenePreloader::LoadProgress{1, 1};
        }, {cached ? 1u : 0u, 1});
    }

    void drawTeam(int side)
    {
        const auto frame = Layout::team(side);
        const int x = frame.x + 12;
        panel(frame.x, frame.y, frame.w, frame.h);
        label(std::format("{} · {} 名", side == 0 ? "我方" : "敵方", teams_[side].size()), 20, x, 88, side == 0 ? positive : negative, 220);
        const std::array<std::pair<const char*, int>, 7> headers{{{"棋子", 32}, {"星", 170}, {"生命", 218},
            {"攻擊", 302}, {"防禦", 376}, {"輕功", 450}, {"裝備", 524}}};
        for (const auto& [title, offset] : headers) label(title, 16, x + offset, 115, muted, 68);
        const auto pointer = PointerInput::instance().logicalPointerUiPosition();
        for (int i = 0; i < static_cast<int>(teams_[side].size()); ++i)
        {
            const auto& unit = *teams_[side][i];
            const auto& stats = *unit.initializedCombatStats;
            const auto row = Layout::row(side, i);
            const bool selected = selected_ && selected_->kind != Kind::Combo && selected_->side == side && selected_->index == i;
            if (selected || (ready_ && contains(row, pointer)))
            {
                panel(row.x, row.y, row.w, row.h, activeFill);
            }
            else if (i % 2 == 0) panel(row.x, row.y, row.w, row.h, quietFill);
            loadedAsset("head", unit.headId, {x, row.y + 1, 24, 24});
            const auto* role = session_.content().role(unit.roleId);
            label(unit.name, 18, x + 32, row.y + 3, chessPieceTierColor(role->Cost), 132);
            label(std::format("★{}", unit.star), 17, x + 170, row.y + 4, gold, 44);
            label(std::to_string(stats.maxHp), 18, x + 218, row.y + 3, positive, 78);
            label(std::to_string(stats.attack), 18, x + 302, row.y + 3, ink, 68);
            label(std::to_string(stats.defence), 18, x + 376, row.y + 3, ink, 68);
            label(std::to_string(stats.speed), 18, x + 450, row.y + 3, context, 68);
            for (int slot = 0; slot < 2; ++slot)
            {
                const int item = slot == 0 ? unit.weaponItemId : unit.armorItemId;
                const auto rect = Layout::equipment(side, i, slot);
                if (item >= 0)
                {
                    if (!loadedAsset("item", item, rect)) label("◇", 16, rect.x + 4, rect.y + 2, gold, 24);
                }
                else label("—", 14, rect.x + 4, rect.y + 4, muted, 24);
            }
        }
        const auto& combos = synergies(side);
        const int start = synergyPage_[side] * Layout::synergiesPerPage;
        for (int i = 0; i < Layout::synergiesPerPage && start + i < static_cast<int>(combos.size()); ++i)
        {
            const auto& combo = combos[start + i];
            const auto rect = Layout::synergy(side, i);
            const auto definition = std::ranges::find(session_.content().combos(), combo.comboId, &ComboDef::id);
            loadedAsset("chess-synergies", definition->iconId, {rect.x, rect.y, 24, 24});
            const int threshold = combo.nextThresholdIndex >= 0 ? combo.nextThresholdIndex : static_cast<int>(combo.thresholds.size()) - 1;
            label(std::format("{}/{}", combo.effectiveCount, combo.thresholds[threshold].requiredCount), 15,
                rect.x + 26, rect.y + 4, positive, 42);
        }
        if (combos.empty()) label("尚無羈絆啟動", 16, x, Layout::synergyTop + 7, muted, 300);
        if (combos.size() > Layout::synergiesPerPage)
        {
            const SDL_Rect next{x + 562, Layout::synergyTop, 30, 48};
            label("›", 22, next.x + 5, next.y + 12, gold, 24);
        }
    }

    void pin(Target target) { pinned_ = target; select(target); }
    void select(std::optional<Target> target)
    {
        if (selected_ == target) return;
        selected_ = target;
        ++revision_;
        detailPage_ = 0;
        detailLines_.clear();
        if (!target) return;
        std::string description;
        detailContext_ = target->side == 0 ? "我方" : "敵方";
        if (target->kind == Kind::Combo)
        {
            const auto& combo = synergies(target->side)[target->index];
            detailTitle_ = combo.name;
            const auto& threshold = combo.thresholds[combo.activeThresholdIndex];
            description = std::format("{}點 · {} · 已啟動\n{}", threshold.requiredCount, threshold.name,
                joinEffectDescriptionRows(threshold.effects, " · "));
            detailContext_ += " · 點擊查看完整羈絆";
        }
        else
        {
            const auto& unit = *teams_[target->side][target->index];
            detailTitle_ = unit.name + std::format(" · {}星", unit.star);
            if (target->kind == Kind::Equipment)
            {
                const int id = target->slot == 0 ? unit.weaponItemId : unit.armorItemId;
                const auto* item = session_.content().item(id);
                detailTitle_ = item->name;
                detailContext_ += " · " + unit.name;
                if (item->addMaxHP) description += std::format("生命 {:+}  ", item->addMaxHP);
                if (item->addAttack) description += std::format("攻擊 {:+}  ", item->addAttack);
                if (item->addDefence) description += std::format("防禦 {:+}  ", item->addDefence);
                if (item->addSpeed) description += std::format("輕功 {:+}  ", item->addSpeed);
                if (!description.empty()) description += '\n';
                for (const auto& row : panelTextRowsForEquipment(chessEquipmentMetadata(session_.content(), id), unit.roleId))
                    description += row.text + '\n';
            }
            else
            {
                for (std::size_t i = 0; i < unit.abilities.size(); ++i)
                {
                    const auto& ability = unit.abilities[i];
                    const auto* magic = session_.content().magic(ability.magicId);
                    const auto operation = Battle::BattleCombatIntentPlanner().operationTypeForAttackArea(magic->AttackAreaType);
                    const char* style = operation == Battle::BattleOperationType::Melee ? "輕擊" :
                        operation == Battle::BattleOperationType::TrackingProjectile ? "重擊" : "遠程";
                    const bool ultimate = i + 1 == unit.abilities.size();
                    description += std::format("{} · {} · {} · 威力 {}\n", ultimate ? "絕招" : "普攻", ability.name, style, ability.powerByStar.front().power);
                    if (ultimate) description += joinEffectDescriptionRows(ability.effects) + '\n';
                }
                description += std::format("武器：{}　防具：{}\n{}", unit.weaponName.empty() ? "無" : unit.weaponName,
                    unit.armorName.empty() ? "無" : unit.armorName, analysis_.initializedStatsNote);
            }
        }
        detailLines_ = wrapLines(description, 100);
    }

    void changeDetailPage(int delta)
    {
        if (!selected_) return;
        pinned_ = selected_;
        detailPage_ = std::clamp(detailPage_ + delta, 0, std::max(0, (static_cast<int>(detailLines_.size()) - 1) / 3));
    }

    void drawDetails()
    {
        const auto frame = Layout::details;
        panel(frame.x, frame.y, frame.w, frame.h);
        if (!ready_ || !selected_)
        {
            label(ready_ ? (tapAnywhereEnabled() ? "快速繼續已開啟" : "檢視器") : "正在準備戰鬥資源", 22, 32, 563, gold, 280);
            label(ready_ ? (tapAnywhereEnabled() ? "點擊任意處即可繼續；若要點選棋子、裝備或羈絆查看詳情，請關閉系統設定中的「戰前點擊任意處繼續」" : "選取棋子查看武學；選取裝備或羈絆圖示查看效果；雙方陣容始終保留在上方") : "正在載入地圖、棋子與武學特效，完成後即可檢視陣容並繼續", 18, 32, 604,
                  ready_ ? muted : ink, 1190);
            return;
        }
        label(detailTitle_, 20, 32, 560, gold, 250);
        label(detailContext_ + (selected_->kind == Kind::Combo ? "" : pinned_ ? " · 已固定" : " · 點擊固定"), 15, 32, 588, muted, 250);
        if (pinned_)
        {
            label("取消固定", 15, 32, 617, context, 120);
        }
        for (int i = 0; i < 3 && detailPage_ * 3 + i < static_cast<int>(detailLines_.size()); ++i)
            label(detailLines_[detailPage_ * 3 + i], 18, 292, 560 + i * 26, ink, 900);
        if (detailLines_.size() > 3)
        {
            const int pages = (static_cast<int>(detailLines_.size()) + 2) / 3;
            label(std::format("{}/{}", detailPage_ + 1, pages), 14, 1196, 588, muted, 54);
            asset("chess-preparation", iconId(Icon::Up), {1202, 553, 28, 24});
            asset("chess-preparation", iconId(Icon::Down), {1202, 613, 28, 24});
        }
    }

    UiTask<void> activateTarget(UiFlow ui, Target target)
    {
        if (target.kind == Kind::Combo)
            co_await showCombo(ui, target.side, synergies(target.side).at(target.index).comboId);
        else
            pin(target);
    }
};

UiTask<void> BattleOverview::load(UiFlow ui)
{
    co_await ui.nextFrame();
    while (!loads_.complete())
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(6);
        do
        {
            loads_.advance();
        } while (!loads_.complete() && std::chrono::steady_clock::now() < deadline);
        co_await ui.nextFrame();
    }
    ready_ = true;
    ++revision_;
}

UiTask<void> BattleOverview::showCombo(UiFlow ui, int side, int comboId)
{
    std::vector<int> roles;
    for (const auto *unit : teams_[side])
    {
        roles.push_back(unit->roleId);
    }
    co_await showChessComboOverview(ui, session_.content(), synergies(side), roles, comboId,
                                    side == 0 ? "我方羈絆" : "敵方羈絆");
}
}

[[nodiscard]] UiTask<void> showChessBattleOverview(UiFlow& ui, const ChessGameSession& session)
{
    BattleOverview view(session);
    co_await ui.run(view);
}
}
