#include "ChessBattleOverview.h"
#include "UIRenderer.h"
#include "UiFlow.h"

#include "Audio.h"
#include "ChessBattleOverviewLayout.h"
#include "ChessEftIds.h"
#include "BattleWugongVfx.h"
#include "BattleSceneRenderCommon.h"
#include "ChessGameSession.h"
#include "ChessGlossaryUi.h"
#include "ChessGuiBattleFlow.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessPresentationHelpers.h"
#include "ChessPvp.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "GameUtil.h"
#include "BiomeKit.h"
#include "PaperSky.h"
#include "ScenePreloader.h"
#include "SystemSettings.h"
#include "UiRegion.h"
#include "UiScreen.h"

#include <array>
#include <chrono>
#include <format>
#include <map>
#include <set>

#ifdef __EMSCRIPTEN__
EM_JS(int, begin_battle_prefetch, (), { return Module.kysLazyAssets.beginPrefetch(); });
EM_JS(void, end_battle_prefetch, (int encounter), { Module.kysLazyAssets.endPrefetch(encounter); });
#endif

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;
namespace Layout = ChessBattleOverviewLayout;

using ScenePreloader::LoadProgress;
using ScenePreloader::LoadState;

std::string fightTextureGroup(int headId)
{
    return std::format("fight/fight{:03}", headId);
}

bool loadedAsset(const std::string& group, int id, UiRect frame)
{
    const auto* texture = TextureManager::getInstance()->findTexture(group, id);
    if (!texture || !texture->loaded || !texture->tex[0]) return false;
    asset(group, id, frame);
    return true;
}

class BattleOverview : public UiScreen<int>
{
private:
    UiTask<void> showCombo(UiFlow ui, int side, int comboId);

public:
    UiTask<void> load(UiFlow ui);
    int battleMusicId() const { return battleMusicId_; }
    BattleOverview(const ChessGameSession& session, bool startWhenReady, const BattleAssetPrefetch& prefetch)
        : session_(session), analysis_(analyzePreparedChessBattle(*session.state().preparedBattle,
              session.content(), session.state().options.battleFrameLimit)), startRequested_(startWhenReady)
    {
        assert(analysis_.combatInitialized);
        setSize(1280, 720);
        for (const auto& unit : analysis_.units) teams_[unit.team].push_back(&unit);
        for (const auto& team : teams_) assert(team.size() <= Layout::maximumUnits);
        rowCount_ = std::max(1, static_cast<int>(std::max(teams_[0].size(), teams_[1].size())));
        detailsFrame_ = Layout::detailsFor(rowCount_);
        detailLinesPerPage_ = std::max(3, (detailsFrame_.h - 18) / 26);
        prepareLoads(prefetch);
        if (!teams_[0].empty())
        {
            select(Target{ Kind::Unit, 0, 0 });
        }
        else if (!teams_[1].empty())
        {
            select(Target{ Kind::Unit, 1, 0 });
        }
        onClick([this]
            {
                if (tapAnywhereEnabled() && loads_.failedAsset().empty()) startRequested_ = true;
            });
        onBack([this]
            {
                pinned_.reset();
                select({ });
            });
    }

private:
    void draw() override
    {
        UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
        panel(16, 16, 1248, 52);
        label("戰前總覽", 24, 32, 29, gold, 180);
        label(analysis_.identity.chosenMapName, 18, 230, 33, muted, 500);
        label("開戰屬性 · 已計入羈絆、內功與裝備", 16, 822, 34, context, 420);
        drawTeam(0);
        drawTeam(1);
        drawDetails();
        panel(16, 652, 1248, 60);
        // Reserve the bottom-left corner for web and mobile platform buttons.
        constexpr int statusX = 96;
        constexpr int statusWidth = 876;
        const bool failed = !loads_.failedAsset().empty();
        if (failed)
        {
            label("無法載入戰鬥資源", Type::pageTitle, statusX, 657, negative, statusWidth);
            label(loads_.failedAsset(), Type::metadata, statusX, 685, ink, statusWidth);
        }
        else if (!loads_.complete())
        {
            label(startRequested_ ? "資源就緒後將自動繼續" : "正在載入戰鬥", Type::pageTitle, statusX, 657, context, statusWidth);
            label(std::format("{} · 載入進度 {}%", loads_.currentLabel(),
                    static_cast<int>(loads_.fraction() * 100)),
                Type::metadata, statusX, 685, ink, statusWidth);
            UIRenderer::getInstance()->fillColor(activeFill, statusX, 705, statusWidth, 3);
            UIRenderer::getInstance()->fillColor(context, statusX, 705,
                static_cast<int>(statusWidth * loads_.fraction()), 3);
        }
        else if (tapAnywhereEnabled())
            label("點擊空白處繼續", 17, statusX, 675, muted, statusWidth);
        auto proceedState = proceed_ ? proceed_->interaction() : ControlState{ };
        proceedState.primary = true;
        controlSurface(Layout::proceed, proceedState);
        const char* labelText = failed ? "重試載入"
            : startRequested_ && !loads_.complete() ? "等候資源就緒"
            : session_.state().options.positionSwapEnabled ? "進入佈陣" : "開始戰鬥";
        controlLabel(Layout::proceed, labelText, Type::sectionTitle, darkLabel);
        if (auto* focused = focusedChild(); focused && focused != proceed_ && focused->hasKeyboardFocus())
        {
            const auto frame = focused->bounds();
            UIRenderer::getInstance()->drawRoundedRect(focusLine, frame.x, frame.y, frame.w, frame.h, Spacing::controlCorner);
        }
    }

    void layout() override
    {
        if (!layoutDirty_)
        {
            return;
        }
        const auto focusFrame = focusedChild() ? std::optional{ focusedChild()->bounds() } : std::nullopt;
        layoutDirty_ = false;
        clearChilds();
        detailTargets_.clear();
        proceed_ = nullptr;
        for (int side = 0; side < 2; ++side)
        {
            for (int row = 0; row < teams_[side].size(); ++row)
            {
                addTarget(Layout::row(side, row), { Kind::Unit, side, row });
                for (int slot = 0; slot < 2; ++slot)
                {
                    const auto& unit = *teams_[side][row];
                    if ((slot == 0 ? unit.weaponItemId : unit.armorItemId) >= 0)
                        addTarget(Layout::equipment(side, row, slot), { Kind::Equipment, side, row, slot });
                }
            }
            const auto& combos = synergies(side);
            const int start = synergyPage_[side] * Layout::synergiesPerPage;
            for (int i = 0; i < Layout::synergiesPerPage && start + i < combos.size(); ++i)
                addTarget(Layout::synergy(side, i, rowCount_), { Kind::Combo, side, start + i });
            if (combos.size() > Layout::synergiesPerPage)
            {
                addControl({ Layout::team(side, rowCount_).x + 574, Layout::synergyTopFor(rowCount_), 30, 48 },
                    [this, side, count = combos.size()]
                    {
                        synergyPage_[side] = (synergyPage_[side] + 1)
                            % ((count + Layout::synergiesPerPage - 1) / Layout::synergiesPerPage);
                        layoutDirty_ = true;
                    });
            }
        }
        if (pinned_)
        {
            addControl({ 28, detailsFrame_.y + 62, 112, 28 }, [this]
                {
                    pinned_.reset();
                    layoutDirty_ = true;
                });
        }
        if (static_cast<int>(detailLines_.size()) > detailLinesPerPage_)
        {
            const int upY = detailsFrame_.y + 4;
            const int downY = detailsFrame_.y + detailsFrame_.h - 40;
            for (const int direction : { -1, 1 })
            {
                addControl({ 1196, direction < 0 ? upY : downY, 40, 36 }, [this, direction]
                    {
                        changeDetailPage(direction);
                    });
            }
        }
        {
            detailDrawing_ = {};
            auto text = UIRenderer::getInstance()->record(detailDrawing_);
            for (int i = 0; i < detailLinesPerPage_ && detailPage_ * detailLinesPerPage_ + i < static_cast<int>(detailLines_.size()); ++i)
            {
                for (const auto& mark : drawChessTermLine(detailLines_[detailPage_ * detailLinesPerPage_ + i], 292, detailsFrame_.y + 10 + i * 26, ink))
                {
                    auto& control = addControl(mark.frame, chessGlossaryAction(*this, mark.frame, mark.topic));
                    detailTargets_.push_back({mark.topic, &control});
                }
            }
        }
        proceed_ = &addControl(Layout::proceed, [this] {
            if (loads_.failedAsset().empty()) startRequested_ = true;
            else retryRequested_ = true;
        });
        if (focusFrame)
        {
            for (const auto& child : getChilds())
            {
                const auto frame = child->bounds();
                if (frame == *focusFrame)
                {
                    child->focus();
                    break;
                }
            }
        }
        if (!focusedChild())
            proceed_->focus();
    }
    void drawTopmostOverlay() override
    {
        if (!isInputOwner()) return;
        auto& pointer = PointerInput::instance();
        if (usesKeyboardFocus() || pointer.hasMouseHover())
            drawChessTermPreview(detailTargets_, hoverTarget(pointer.logicalPointerUiPosition()));
    }

    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.action == UiNavigation::PageUp || navigation.action == UiNavigation::PageDown)
        {
            changeDetailPage(navigation.step());
            return true;
        }
        return navigateFocus(navigation);
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        if (event.phase == PointerPhase::Wheel && detailsFrame_.contains(event.uiPosition)
            && static_cast<int>(detailLines_.size()) > detailLinesPerPage_)
        {
            changeDetailPage(event.wheel.y > 0 ? -1 : 1);
            return PointerResult::Handled;
        }
        return PointerResult::Ignored;
    }

    enum class Kind { Unit, Equipment, Combo };
    struct Target
    {
        Kind kind{};
        int side{};
        int index{};
        int slot{};
        bool operator==(const Target&) const = default;
    };
    const ChessGameSession& session_;
    ChessPreparedBattleAnalysis analysis_;
    int battleMusicId_ = -1;
    bool startRequested_{};
    bool retryRequested_{};
    std::array<std::vector<const ChessPreparedBattleUnitAnalysis*>, 2> teams_;
    int rowCount_{};
    UiRect detailsFrame_{};
    int detailLinesPerPage_{};
    std::array<int, 2> synergyPage_{};
    ScenePreloader::LoadQueue loads_;
    bool layoutDirty_ = true;
    UiRegion* proceed_{ };
    std::optional<Target> selected_;
    std::optional<Target> pinned_;
    int detailPage_{};
    std::string detailTitle_;
    std::string detailContext_;
    std::vector<PanelTextPhysicalLine> detailLines_;
    std::vector<ChessTermTarget> detailTargets_;
    UIRenderer::Drawing detailDrawing_;

    UiRegion& addControl(UiRect frame, UiAction action)
    {
        auto& region = *addChild<UiRegion>();
        region.setFrame(frame);
        region.onClick(std::move(action));
        return region;
    }

    void addTarget(UiRect frame, Target target)
    {
        auto& region = addControl(frame, [this, target](UiFlow ui)
            {
                return activateTarget(std::move(ui), target);
            });
        region.onHover([this, target]
            {
                if (!pinned_)
                {
                    select(target);
                }
            });
    }

    bool tapAnywhereEnabled() const { return SystemSettings::getInstance()->data().preBattleTapAnywhere; }

    const std::vector<ChessComboMetadata>& synergies(int side) const
    {
        return side == 0 ? analysis_.allySynergies : analysis_.enemySynergies;
    }

    void prepareLoads(const BattleAssetPrefetch& prefetch)
    {
        std::set<std::pair<std::string, int>> portraits;
        std::set<std::string> groups;
        for (const auto& unit : analysis_.units)
        {
            portraits.emplace("head", unit.headId);
            if (unit.weaponItemId >= 0) portraits.emplace("item", unit.weaponItemId);
            if (unit.armorItemId >= 0) portraits.emplace("item", unit.armorItemId);
            groups.insert(fightTextureGroup(unit.headId));
        }
        for (int side = 0; side < 2; ++side)
            for (const auto& combo : synergies(side))
            {
                const auto definition = std::ranges::find(session_.content().combos(), combo.comboId, &ComboDef::id);
                assert(definition != session_.content().combos().end());
                portraits.emplace("chess-synergies", definition->iconId);
            }
        for (const auto& [group, id] : portraits) textureLoad("棋子與裝備圖示", group, id);
        textureGroupLoad("介面圖示", "chess-preparation", ScenePreloader::LoadPolicy::Optional);
        textureGroupLoad("戰場雲層", "cloud", ScenePreloader::LoadPolicy::Optional);
        std::set<std::string> vfxGroups;
        vfxGroups.emplace(BattleCommonVfxGroup);
        std::set<int> effects{EFT_DEFAULT_WUGONG, EFT_SHIELD_BLAST_VFX, EFT_BLADE_PROJECTILE};
        effects.insert(analysis_.presentationAssets.visualEffectIds.begin(), analysis_.presentationAssets.visualEffectIds.end());
        for (const int id : effects) collectBattleVfxGroups(vfxGroups, id);
        prefetch.groups(vfxGroups);
        groups.insert(vfxGroups.begin(), vfxGroups.end());
        for (const auto& path : groups) textureGroupLoad(path.starts_with("fight/") ? "棋子動作" : "武學特效", path);
        loads_.add("通用特效資料", [](bool) {
            battleCommonVfxClip(BattleCommonVfx::Block);
            return LoadProgress{1, 1};
        });
        for (int id : effects)
        {
            if (battleVfxPackageId(id) < 0) continue;
            loads_.add("武學特效資料", [id](bool) {
                battleWugongVfxProfile(id);
                return LoadProgress{1, 1};
            });
        }
        std::string skillNames;
        for (const auto& unit : analysis_.units) skillNames += unit.skillNames;
        BattleSceneRenderCommon::queueFloatingTextGlyphs(loads_, skillNames);
        const auto map = session_.content().battleMaps().find(analysis_.identity.chosenMapId);
        assert(map != session_.content().battleMaps().end());
        const int battlefield = session_.state().preparedBattle->layout == PreparedChessBattleLayout::PvpArena
            ? ChessPvpMapLayout::BattlefieldId : map->second.battlefieldId;
        const auto terrain = session_.content().battlefields().find(battlefield);
        assert(terrain != session_.content().battlefields().end());
        const bool fullMapEarthSupported = KysChess::supportsFullMapEarthCanvas(
            Engine::getInstance()->getMaxTextureSize(), GameUtil::isLegacyBrowser());
        const auto kit = KysChess::resolveBattlefieldBiomeKit(terrain->second).value();
        // Classic lighting scatters through these props, including after a mid-battle view switch.
        std::map<BiomeKitPack, std::set<int>> whiteMasks;
        for (const auto& cell : kit.cells)
            for (const auto ref : {cell.foregroundPrimary, cell.foregroundSecondary})
                if (ref.valid()) whiteMasks[ref.pack].insert(ref.spriteId);
        for (const auto pack : kit.requiredPacks)
        {
            const std::string group(biomeKitTextureGroup(pack));
            prefetch.texture(group);
            loads_.addTextureGroup("場景模組", group, ScenePreloader::LoadPolicy::Required, std::move(whiteMasks[pack]));
        }
        if (fullMapEarthSupported && SystemSettings::getInstance()->data().paperBattleView)
        {
            // Paper sky has a built-in gradient fallback if unavailable.
            prefetch.texture(PaperSky::PanoramaGroup, 0);
            textureLoad("戰場天空", PaperSky::PanoramaGroup, 0, ScenePreloader::LoadPolicy::Optional);
        }
        battleMusicId_ = session_.state().preparedBattle->kind == PreparedChessBattleKind::Standalone
            ? map->second.musicId
            : getRandomBattleMusic();
        audioLoad("戰場音樂", BattleAudio::Music, battleMusicId_);
        for (const int id : analysis_.presentationAssets.attackSoundIds)
            audioLoad("攻擊音效", BattleAudio::Attack, id);
        for (const int id : analysis_.presentationAssets.impactSoundIds)
            audioLoad("武學音效", BattleAudio::Effect, id);
    }

    void textureLoad(
        const std::string& title, const std::string& group, int id,
        ScenePreloader::LoadPolicy policy = ScenePreloader::LoadPolicy::AllowMissing)
    {
        loads_.addTexture(title, group, id, policy);
    }

    void textureGroupLoad(
        const std::string& title, const std::string& path,
        ScenePreloader::LoadPolicy policy = ScenePreloader::LoadPolicy::AllowMissing)
    {
        loads_.addTextureGroup(title, path, policy);
    }

    void audioLoad(const std::string& title, BattleAudio kind, int id)
    {
        if (id < 0) return;
        loads_.add(title, [kind, id, title](bool retry) {
            const auto readiness = Audio::getInstance()->preloadBattleAudio(kind, id, retry);
            if (readiness == AssetReadiness::Loading) return LoadProgress{.state = LoadState::Waiting};
            if (readiness == AssetReadiness::Failed)
                return LoadProgress{.state = LoadState::Failed, .failedAsset = std::format("{} {}", title, id)};
            return LoadProgress{1, 1};
        });
    }

    void drawTeam(int side)
    {
        const auto frame = Layout::team(side, rowCount_);
        const int x = frame.x + 12;
        panel(frame.x, frame.y, frame.w, frame.h);
        label(std::format("{} · {} 名", side == 0 ? "我方" : "敵方", teams_[side].size()), 20, x, 88, side == 0 ? positive : negative, 220);
        const std::array headers{ "棋子", "星", "生命", "攻擊", "防禦", "輕功", "裝備" };
        for (int column = 0; column < headers.size(); ++column)
        {
            const auto cell = Layout::columns.cell({ x, 115, 592, 20 }, column + 1);
            label(headers[column], 16, cell.x, cell.y, muted, 68);
        }
        const auto pointer = PointerInput::instance().logicalPointerUiPosition();
        for (int i = 0; i < static_cast<int>(teams_[side].size()); ++i)
        {
            const auto& unit = *teams_[side][i];
            const auto& stats = *unit.initializedCombatStats;
            const auto row = Layout::row(side, i);
            const bool selected = selected_ && selected_->kind != Kind::Combo && selected_->side == side && selected_->index == i;
            if (selected || row.contains(pointer))
            {
                panel(row.x, row.y, row.w, row.h, activeFill);
            }
            else if (i % 2 == 0) panel(row.x, row.y, row.w, row.h, quietFill);
            loadedAsset("head", unit.headId, {x, row.y + 1, 24, 24});
            const auto name = Layout::columns.cell(row, 1);
            const auto star = Layout::columns.cell(row, 2);
            label(unit.name, 18, name.x, name.y + 3, chessPieceTierColor(unit.tier), name.w - 6);
            label(std::format("★{}", unit.star), 17, star.x, star.y + 4, gold, star.w - 4);
            const std::array values{ stats.maxHp, stats.attack, stats.defence, stats.speed };
            const std::array colors{ positive, ink, ink, context };
            for (int column = 0; column < values.size(); ++column)
            {
                const auto cell = Layout::columns.cell(row, column + 3);
                label(std::to_string(values[column]), 18, cell.x, cell.y + 3, colors[column], cell.w - 6);
            }
            for (int slot = 0; slot < 2; ++slot)
            {
                const int item = slot == 0 ? unit.weaponItemId : unit.armorItemId;
                const auto rect = Layout::equipment(side, i, slot);
                if (item >= 0)
                {
                    if (!loadedAsset("item", item, rect)) label("◇", 16, rect.x + 4, rect.y + 2, gold, 24);
                }
            }
        }
        const auto& combos = synergies(side);
        const int start = synergyPage_[side] * Layout::synergiesPerPage;
        const int synergyTop = Layout::synergyTopFor(rowCount_);
        for (int i = 0; i < Layout::synergiesPerPage && start + i < static_cast<int>(combos.size()); ++i)
        {
            const auto& combo = combos[start + i];
            const auto rect = Layout::synergy(side, i, rowCount_);
            const auto definition = std::ranges::find(session_.content().combos(), combo.comboId, &ComboDef::id);
            loadedAsset("chess-synergies", definition->iconId, {rect.x, rect.y, 24, 24});
            const int threshold = combo.nextThresholdIndex >= 0 ? combo.nextThresholdIndex : static_cast<int>(combo.thresholds.size()) - 1;
            label(std::format("{}/{}", combo.effectiveCount, combo.thresholds[threshold].requiredCount), 15,
                rect.x + 26, rect.y + 4, positive, 42);
        }
        if (combos.empty()) label("尚無羈絆啟動", 16, x, synergyTop + 7, muted, 300);
        if (combos.size() > Layout::synergiesPerPage)
        {
            const UiRect next{ x + 562, synergyTop, 30, 48 };
            label("›", 22, next.x + 5, next.y + 12, gold, 24);
        }
    }

    void pin(Target target)
    {
        if (pinned_ != target)
        {
            pinned_ = target;
            layoutDirty_ = true;
        }
        select(target);
    }
    void select(std::optional<Target> target)
    {
        if (selected_ == target) return;
        selected_ = target;
        layoutDirty_ = true;
        detailPage_ = 0;
        detailLines_.clear();
        if (!target) return;
        std::vector<PanelTextSourceRow> rows;
        const auto appendRows = [&](std::vector<PanelTextSourceRow> section)
        {
            rows.insert(rows.end(), std::make_move_iterator(section.begin()), std::make_move_iterator(section.end()));
        };
        detailContext_ = target->side == 0 ? "我方" : "敵方";
        if (target->kind == Kind::Combo)
        {
            const auto& combo = synergies(target->side)[target->index];
            detailTitle_ = combo.name;
            const auto& threshold = combo.thresholds[combo.activeThresholdIndex];
            rows.push_back({.text = std::format("{}點 · {} · 已啟動", threshold.requiredCount, threshold.name)});
            appendRows(panelTextRowsForEffectDescription(threshold.effects));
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
                appendRows(panelTextRowsForEquipment(chessEquipmentMetadata(session_.content(), id), unit.roleId));
            }
            else
            {
                for (const auto& ability : unit.abilities)
                {
                    const std::string dashNote = ability.dashAttackSpeed
                        ? std::format(" · 衝刺 {:.2f}/秒", *ability.dashAttackSpeed)
                        : std::string{};
                    rows.push_back({.text = std::format("{} · {} · {} · {} · 威力 {} · 攻速 {:.2f}/秒{} · 出招距離 {:.0f} 像素",
                        ability.ultimate ? "絕招" : "普攻", ability.name, chessAttackFormLabel(ability.form),
                        chessMagicTypeLabel(ability.magicType), ability.powerByStar.front().power,
                        ability.attackSpeed, dashNote, ability.attackReachPixels)});
                    rows.push_back({.text = ability.geometry.text, .terms = ability.geometry.terms});
                    appendRows(panelTextRowsForEffectDescription(ability.effects));
                }
            }
        }
        for (auto& row : rows)
        {
            row.fontSizeDelta = 0;
            row.glossary = {};
            std::erase_if(row.terms, [](const ChessTermSpan& span) { return std::holds_alternative<ChessTerm>(span.topic); });
        }
        detailLines_ = layoutPanelText(rows, 900, 18, true).lines;
    }

    void changeDetailPage(int delta)
    {
        if (!selected_) return;
        pinned_ = selected_;
        detailPage_ = std::clamp(detailPage_ + delta, 0,
            std::max(0, (static_cast<int>(detailLines_.size()) - 1) / detailLinesPerPage_));
        layoutDirty_ = true;
    }

    void drawDetails()
    {
        const auto frame = detailsFrame_;
        panel(frame.x, frame.y, frame.w, frame.h);
        if (!selected_)
        {
            return;
        }
        label(detailTitle_, 20, 32, frame.y + 10, gold, 250);
        label(detailContext_ + (selected_->kind == Kind::Combo ? "" : pinned_ ? " · 已固定" : " · 點擊固定"), 15, 32, frame.y + 38, muted, 250);
        if (pinned_)
        {
            const UiRect unpinFrame{ 28, frame.y + 62, 112, 28 };
            controlButton(unpinFrame, "取消固定", 15, { .quiet = true }, std::nullopt, context);
        }
        UIRenderer::getInstance()->draw(detailDrawing_);
        if (static_cast<int>(detailLines_.size()) > detailLinesPerPage_)
        {
            const int pages = (static_cast<int>(detailLines_.size()) + detailLinesPerPage_ - 1) / detailLinesPerPage_;
            label(std::format("{}/{}", detailPage_ + 1, pages), 14, 1196, frame.y + (frame.h - 14) / 2, muted, 54);
            asset("chess-preparation", iconId(Icon::Up), {1202, frame.y + 10, 28, 24});
            asset("chess-preparation", iconId(Icon::Down), {1202, frame.y + frame.h - 34, 28, 24});
        }
    }

    UiTask<void> activateTarget(UiFlow ui, Target target)
    {
        if (target.kind == Kind::Combo)
            co_await showCombo(ui, target.side, synergies(target.side).at(target.index).comboId);
        else if (pinned_ == target)
        {
            pinned_.reset();
            layoutDirty_ = true;
        }
        else
            pin(target);
    }
};

UiTask<void> BattleOverview::load(UiFlow ui)
{
    co_await ui.nextDisplayFrame();
    while (!loads_.complete())
    {
        if (!loads_.failedAsset().empty() && !retryRequested_)
        {
            co_await ui.nextAnimationTick();
            continue;
        }
        ScenePreloader::advanceForFrame(loads_, retryRequested_);
        if (!loads_.complete()) co_await ui.nextAnimationTick();
    }
    while (!startRequested_ || !ui.ownsInput(*this) || actionRunning())
        co_await ui.nextAnimationTick();
    co_await complete(0);
}

UiTask<void> BattleOverview::showCombo(UiFlow ui, int side, int comboId)
{
    const ChessComboBrowseData source{
        .content = &session_.content(),
        .combos = synergies(side),
        .units = analysis_.units,
        .team = side,
        .title = side == 0 ? "我方羈絆" : "敵方羈絆",
    };
    co_await showChessComboOverview(ui, source, comboId);
}
}

BattleAssetPrefetch::BattleAssetPrefetch(const ChessGameSession& session)
{
#ifdef __EMSCRIPTEN__
    encounter_ = begin_battle_prefetch();
    const auto& roster = session.state().preparedBattle->units;
    for (const auto& unit : roster)
    {
        const auto& role = *session.content().role(unit.roleId);
        if (role.HeadID >= 0) texture("head", role.HeadID);
        if (unit.weaponItemId >= 0) texture("item", unit.weaponItemId);
        if (unit.armorItemId >= 0) texture("item", unit.armorItemId);
    }
    for (const auto& unit : roster)
    {
        const auto& role = *session.content().role(unit.roleId);
        if (role.HeadID >= 0) texture(fightTextureGroup(role.HeadID));
    }
#endif
}

BattleAssetPrefetch::~BattleAssetPrefetch()
{
#ifdef __EMSCRIPTEN__
    end_battle_prefetch(encounter_);
#endif
}

void BattleAssetPrefetch::texture(const std::string& group, int id) const
{
#ifdef __EMSCRIPTEN__
    TextureManager::getInstance()->prefetchTexture(encounter_, group, id);
#endif
}

void BattleAssetPrefetch::groups(const std::set<std::string>& groupPaths) const
{
#ifdef __EMSCRIPTEN__
    for (const auto& path : groupPaths) texture(path);
#endif
}

[[nodiscard]] UiTask<int> showChessBattleOverview(
    UiFlow& ui, const ChessGameSession& session, bool startWhenReady, const BattleAssetPrefetch* prefetch)
{
    std::optional<BattleAssetPrefetch> localPrefetch;
    if (!prefetch) prefetch = &localPrefetch.emplace(session);
    BattleOverview view(session, startWhenReady, *prefetch);
    co_await ui.run(view, view.load(ui));
    co_return view.battleMusicId();
}
}
