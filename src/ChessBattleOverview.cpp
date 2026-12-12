#include "ChessBattleOverview.h"
#include "ChessProgressionPlan.h"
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

void rightLabel(const std::string& text, int size, UiRect cell, Color color)
{
    Font::getInstance()->draw(text, size, cell.x + cell.w - 8 - displayTextAdvance(text, size), cell.y, color);
}

ControlState detailControlState(const UiRegion& control)
{
    auto state = control.interaction();
    state.selected = control.getState() == Widget::NodePress;
    return state;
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
              session.content(), session.state().options.battleFrameLimit, EffectDescriptionStyle::Full)),
          startRequested_(startWhenReady)
    {
        assert(analysis_.combatInitialized);
        setSize(1280, 720);
        for (const auto& unit : analysis_.units) teams_[unit.team].push_back(&unit);
        for (const auto& team : teams_) assert(team.size() <= Layout::maximumUnits);
        rowCount_ = std::max(1, static_cast<int>(std::max(teams_[0].size(), teams_[1].size())));
        synergyRows_ = std::max(synergies(0).size(), synergies(1).size()) > Layout::synergiesPerRow ? 2 : 1;
        detailsFrame_ = Layout::detailsFor(rowCount_, synergyRows_);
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
                const auto* focused = focusedChild();
                if (usesKeyboardFocus() && focused && !focused->enabled()) return;
                if (tapAnywhereEnabled() && loads_.failedAsset().empty()) startRequested_ = true;
            });
        onBack([this]
            {
                if (abilityIndex_)
                {
                    closeAbility();
                    return;
                }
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
        label("開戰數值", Type::metadata, 1184, 34, context, 64);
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
                addControl(Layout::synergyPager(side, rowCount_),
                    [this, side, count = combos.size()]
                    {
                        synergyPage_[side] = (synergyPage_[side] + 1)
                            % ((count + Layout::synergiesPerPage - 1) / Layout::synergiesPerPage);
                        layoutDirty_ = true;
                    });
            }
        }
        layoutDetails();
        proceed_ = &addControl(Layout::proceed, [this] {
            if (loads_.failedAsset().empty()) startRequested_ = true;
            else retryRequested_ = true;
        });
        const auto restoreFocus = std::exchange(detailFocusFrame_, std::nullopt).or_else([&] { return focusFrame; });
        if (restoreFocus)
        {
            for (const auto& child : getChilds())
            {
                if (child->enabled() && child->bounds() == *restoreFocus)
                {
                    child->focus();
                    break;
                }
            }
        }
        if (!focusedChild())
        {
            const auto next = std::ranges::find_if(pageControls_, [](const auto* control) { return control && control->enabled(); });
            if (focusFrame && next != pageControls_.end()
                && (*focusFrame == Layout::detailPageButton(Layout::detailIdentity(detailsFrame_), 0)
                    || *focusFrame == Layout::detailPageButton(Layout::detailIdentity(detailsFrame_), 1)))
                (*next)->focus();
            else
                proceed_->focus();
        }
    }
    void drawTopmostOverlay() override
    {
        if (!isInputOwner()) return;
        auto& pointer = PointerInput::instance();
        if (usesKeyboardFocus() || pointer.hasMouseHover())
        {
            const auto* target = hoverTarget(pointer.logicalPointerUiPosition());
            if (drawChessTermPreview(detailTargets_, target)) return;
            // When another target is pinned, hovering a synergy chip still shows its active bonus tooltip.
            if (pinned_ && pointer.hasMouseHover())
            {
                const auto pos = pointer.logicalPointerUiPosition();
                for (int side = 0; side < 2; ++side)
                {
                    const auto& combos = synergies(side);
                    const int start = synergyPage_[side] * Layout::synergiesPerPage;
                    for (int i = 0; i < Layout::synergiesPerPage && start + i < static_cast<int>(combos.size()); ++i)
                    {
                        const auto rect = Layout::synergy(side, i, rowCount_);
                        if (!rect.contains(pos)) continue;
                        const auto& combo = combos[start + i];
                        const auto& threshold = combo.thresholds[combo.activeThresholdIndex];
                        const auto& definition = comboDefinition(combo.comboId).thresholds[combo.activeThresholdIndex];
                        auto rows = effectRows(describeGameplayEffectsAndManagementRules(
                            definition.effects, definition.managementRules, EffectDescriptionStyle::Compact));
                        rows.insert(rows.begin(), {
                            .text = std::format("{} · {}點 · {}（點擊查看）",
                                side == 0 ? "我方" : "敵方", threshold.requiredCount, threshold.name),
                            .spacingAfter = 4, .tone = PanelTextTone::Heading,
                        });
                        drawChessInfoPreview(ChessInfoCardContent{ .title = combo.name, .rows = std::move(rows) }, rect);
                        return;
                    }
                }
            }
        }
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
            && detailPages_.size() > 1 && event.wheel.y != 0)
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
    int synergyRows_{};
    UiRect detailsFrame_{};
    std::array<int, 2> synergyPage_{};
    ScenePreloader::LoadQueue loads_;
    bool layoutDirty_ = true;
    UiRegion* proceed_{ };
    std::optional<Target> selected_;
    std::optional<Target> pinned_;
    std::optional<int> abilityIndex_;
    std::optional<UiRect> detailFocusFrame_;
    int detailPage_{};
    std::string detailTitle_;
    std::string detailContext_;
    std::vector<std::vector<PanelTextPhysicalLine>> detailPages_;
    UiRegion* pinControl_{};
    UiRegion* abilityBack_{};
    std::array<UiRegion*, 2> abilityControls_{};
    std::array<UiRegion*, 2> pageControls_{};
    std::vector<UiRegion*> detailControls_;
    std::vector<ChessTermTarget> detailTargets_;
    UIRenderer::Drawing detailDrawing_;

    UiRegion& addControl(UiRect frame, UiAction action)
    {
        auto& region = *addChild<UiRegion>();
        region.setFrame(frame);
        region.onClick(std::move(action));
        return region;
    }

    UiRegion* addDetailControl(UiRect frame, UiAction action)
    {
        auto* control = &addControl(frame, std::move(action));
        detailControls_.push_back(control);
        return control;
    }

    void invalidateDetailControls()
    {
        // Input can dispatch again before layout replaces the inspector's controls.
        for (auto* control : detailControls_) control->setEnabled(false);
        layoutDirty_ = true;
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

    const ComboDef& comboDefinition(int id) const
    {
        const auto& definitions = session_.content().combos();
        const auto definition = std::ranges::find(definitions, id, &ComboDef::id);
        assert(definition != definitions.end());
        return *definition;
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
                portraits.emplace("chess-synergies", comboDefinition(combo.comboId).iconId);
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
        const auto visualTheme = KysChess::chessBattleThemeForSession(session_.state(), session_.content());
        const auto kit = KysChess::resolveBattlefieldBiomeKit(terrain->second, visualTheme.biomeTheme).value();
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
        const auto frame = Layout::team(side, rowCount_, synergyRows_);
        const int x = frame.x + 12;
        panel(frame.x, frame.y, frame.w, frame.h);
        label(std::format("{} · {} 名", side == 0 ? "我方" : "敵方", teams_[side].size()), 20, x, 88, side == 0 ? positive : negative, 220);
        const std::array headers{ "棋子", "星", "生命", "攻擊", "防禦", "輕功", "裝備" };
        for (int column = 0; column < headers.size(); ++column)
        {
            const int tableColumn = column == headers.size() - 1 ? Layout::equipmentColumn : column + 1;
            const auto cell = Layout::columns.cell({ x, 115, 592, 20 }, tableColumn);
            if (tableColumn >= Layout::statColumnStart && tableColumn < Layout::statColumnEnd)
                rightLabel(headers[column], Type::metadata, cell, muted);
            else
                label(headers[column], Type::metadata, cell.x, cell.y, muted, cell.w);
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
                auto cell = Layout::columns.cell(row, column + Layout::statColumnStart);
                cell.y += 3;
                rightLabel(std::to_string(values[column]), Type::body, cell, colors[column]);
            }
            for (int slot = 0; slot < 2; ++slot)
            {
                const int item = slot == 0 ? unit.weaponItemId : unit.armorItemId;
                const auto rect = Layout::equipment(side, i, slot);
                if (item >= 0)
                {
                    const bool eqSelected = selected_ && selected_->kind == Kind::Equipment
                        && selected_->side == side && selected_->index == i && selected_->slot == slot;
                    if (eqSelected || rect.contains(pointer))
                    {
                        controlSurface(rect, { .hovered = rect.contains(pointer), .selected = eqSelected });
                    }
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
            const bool synSelected = selected_ && selected_->kind == Kind::Combo
                && selected_->side == side && selected_->index == start + i;
            const bool synHovered = rect.contains(pointer);
            if (synSelected || synHovered)
            {
                controlSurface(rect, { .hovered = synHovered, .selected = synSelected });
            }
            loadedAsset("chess-synergies", comboDefinition(combo.comboId).iconId, {rect.x + 2, rect.y, 24, 24});
            const int threshold = combo.nextThresholdIndex >= 0 ? combo.nextThresholdIndex : static_cast<int>(combo.thresholds.size()) - 1;
            label(std::format("{}/{}", combo.effectiveCount, combo.thresholds[threshold].requiredCount), 15,
                rect.x + 28, rect.y + 4, synHovered || synSelected ? gold : positive, 40);
        }
        if (combos.empty()) label("尚無羈絆啟動", 16, x, synergyTop + 7, muted, 300);
        if (combos.size() > Layout::synergiesPerPage)
        {
            const auto next = Layout::synergyPager(side, rowCount_);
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
        invalidateDetailControls();
        selected_ = target;
        abilityIndex_.reset();
        detailFocusFrame_.reset();
        detailPage_ = 0;
        detailPages_.clear();
        if (!target) return;
        detailContext_ = target->side == 0 ? "我方" : "敵方";
        std::vector<PanelTextSourceRow> rows;
        if (target->kind == Kind::Combo)
        {
            const auto& combo = synergies(target->side)[target->index];
            detailTitle_ = combo.name;
            const auto& threshold = combo.thresholds[combo.activeThresholdIndex];
            const auto& definition = comboDefinition(combo.comboId).thresholds[combo.activeThresholdIndex];
            rows = effectRows(describeGameplayEffectsAndManagementRules(
                definition.effects, definition.managementRules, EffectDescriptionStyle::Compact));
            rows.insert(rows.begin(), {.text = std::format("{}點 · {} · 已啟動", threshold.requiredCount, threshold.name),
                .fontSizeDelta = 2, .spacingAfter = 4, .tone = PanelTextTone::Heading});
            detailContext_ += " · 點擊羈絆查看";
        }
        else
        {
            const auto& unit = selectedUnit();
            if (target->kind == Kind::Equipment)
            {
                const int id = target->slot == 0 ? unit.weaponItemId : unit.armorItemId;
                const auto* item = session_.content().item(id);
                detailTitle_ = item->name;
                detailContext_ += " · " + unit.name;
                rows = panelTextRowsForEquipment(chessEquipmentMetadata(session_.content(), id), unit.roleId);
            }
            else
            {
                detailTitle_ = unit.name;
                detailContext_ += std::format(" · ★{}", unit.star);
            }
        }
        if (!rows.empty()) setDetailPages(std::move(rows));
    }

    const ChessPreparedBattleUnitAnalysis& selectedUnit() const
    {
        return *teams_[selected_->side][selected_->index];
    }

    static std::vector<PanelTextSourceRow> effectRows(const RenderedEffectDescription& effects)
    {
        auto rows = panelTextRowsForEffectDescription(effects);
        for (auto& row : rows) row.tone = PanelTextTone::Effect;
        return rows;
    }

    void setDetailPages(std::vector<PanelTextSourceRow> rows)
    {
        for (auto& row : rows)
        {
            row.glossary = {};
            std::erase_if(row.terms, [](const ChessTermSpan& span) { return std::holds_alternative<ChessTerm>(span.topic); });
        }
        const auto body = detailTextFrame();
        detailPages_ = paginatePanelText(layoutPanelText(rows, body.w, Type::metadata, true), body.h);
    }

    UiRect detailTextFrame() const
    {
        auto frame = Layout::detailBody(detailsFrame_);
        if (abilityIndex_) UiGeometry::takeTop(frame, 32);
        return frame;
    }

    UiRect abilityBackFrame() const
    {
        const auto frame = Layout::detailBody(detailsFrame_);
        return { frame.x + frame.w - 104, frame.y, 104, 28 };
    }

    void openAbility(int index)
    {
        invalidateDetailControls();
        pin(*selected_);
        abilityIndex_ = index;
        detailPage_ = 0;
        detailFocusFrame_ = abilityBackFrame();
        const auto& ability = selectedUnit().abilities[index];
        auto rows = effectRows(ability.effects);
        rows.insert(rows.begin(), {
            {.text = std::format("{} · 出招距離 {:.0f} 像素", chessMagicTypeLabel(ability.magicType), ability.attackReachPixels)},
            {.text = ability.geometry.text, .spacingAfter = 5, .terms = ability.geometry.terms},
        });
        setDetailPages(std::move(rows));
    }

    void closeAbility()
    {
        invalidateDetailControls();
        detailFocusFrame_ = Layout::abilityCard(Layout::detailBody(detailsFrame_), *abilityIndex_);
        abilityIndex_.reset();
        detailPage_ = 0;
        detailPages_.clear();
    }

    void changeDetailPage(int delta)
    {
        if (detailPages_.size() <= 1) return;
        const int next = std::clamp(detailPage_ + delta, 0, static_cast<int>(detailPages_.size()) - 1);
        if (next == detailPage_) return;
        pinned_ = selected_;
        detailPage_ = next;
        layoutDirty_ = true;
    }

    void drawAbilityHeading(const ChessAbilityMetadata& ability, UiRect frame)
    {
        label(ability.ultimate ? "絕招" : "普攻", Type::metadata, frame.x, frame.y + 2, muted, 36);
        label(ability.name, Type::body, frame.x + 44, frame.y, gold, frame.w - 44);
    }

    std::string abilityStats(const ChessAbilityMetadata& ability)
    {
        auto stats = std::format("{} · 威力 {} · {:.2f}攻擊/s", chessAttackFormLabel(ability.form),
            ability.powerByStar.front().power, ability.attackSpeed);
        if (ability.dashAttackSpeed) stats += std::format(" · 衝刺 {:.2f}攻擊/s", *ability.dashAttackSpeed);
        return stats;
    }

    void recordAbilityCard(const ChessAbilityMetadata& ability, UiRect frame)
    {
        auto content = UiGeometry::inset(frame, 12, 8);
        auto heading = UiGeometry::takeTop(content, 20, 3);
        label(abilityStats(ability), Type::metadata, content.x, content.y, muted, content.w);
        UiGeometry::takeTop(content, 21);

        const auto* definition = ability.ultimate ? session_.content().magicEffect(ability.magicId) : nullptr;
        const auto preview = definition ? layoutPanelText(effectRows(describeGameplayEffects(
            definition->effects, EffectDescriptionStyle::Compact)), content.w, Type::metadata, false) : PanelTextLayout{};
        std::size_t end = preview.lines.size();
        while (end > 0)
        {
            const auto& last = preview.lines[end - 1];
            if (last.y + last.fontSize <= content.h) break;
            const auto row = last.sourceRow;
            while (end > 0 && preview.lines[end - 1].sourceRow == row) --end;
        }
        const std::string detail = end < preview.lines.size() ? "更多效果 ›" : "詳情 ›";
        const int detailW = displayTextAdvance(detail, Type::metadata);
        const auto more = UiGeometry::takeRight(heading, detailW, 8);
        drawAbilityHeading(ability, heading);
        Font::getInstance()->draw(detail, Type::metadata, more.x, more.y + 2, context);
        drawClickableUnderline(more.x, more.y + 2 + Type::metadata, detailW, context);
        for (const auto& line : std::span(preview.lines).first(end))
            Font::getInstance()->draw(line.text, line.fontSize, content.x + line.indentPixels,
                content.y + line.y, panelTextColor(line.tone));
    }

    void layoutDetails()
    {
        detailControls_.clear();
        detailTargets_.clear();
        detailDrawing_ = {};
        pinControl_ = nullptr;
        abilityBack_ = nullptr;
        abilityControls_.fill(nullptr);
        pageControls_.fill(nullptr);
        if (!selected_) return;

        const auto identity = Layout::detailIdentity(detailsFrame_);
        if (selected_->kind != Kind::Combo || pinned_)
        {
            pinControl_ = addDetailControl({ identity.x, identity.y + 46, 88, 30 }, [this]
                {
                    if (pinned_) pinned_.reset();
                    else pinned_ = selected_;
                    layoutDirty_ = true;
                });
        }
        if (detailPages_.size() > 1)
        {
            pageControls_[0] = addDetailControl(Layout::detailPageButton(identity, 0), [this] { changeDetailPage(-1); });
            pageControls_[1] = addDetailControl(Layout::detailPageButton(identity, 1), [this] { changeDetailPage(1); });
            pageControls_[0]->setEnabled(detailPage_ > 0);
            pageControls_[1]->setEnabled(detailPage_ + 1 < static_cast<int>(detailPages_.size()));
        }

        auto text = UIRenderer::getInstance()->record(detailDrawing_);
        const auto body = Layout::detailBody(detailsFrame_);
        if (abilityIndex_)
        {
            const auto& ability = selectedUnit().abilities[*abilityIndex_];
            const auto back = abilityBackFrame();
            const std::string statsText = abilityStats(ability);
            const int statsW = std::min(displayTextAdvance(statsText, Type::metadata) + 4, std::max(120, (back.x - body.x) / 2));
            const int headingW = std::max(140, back.x - body.x - statsW - 20);
            drawAbilityHeading(ability, {body.x, body.y + 4, headingW, 24});
            label(statsText, Type::metadata, body.x + headingW + 12, body.y + 6, muted, statsW);
            abilityBack_ = addDetailControl(back, [this] { closeAbility(); });
        }
        else if (selected_->kind == Kind::Unit)
        {
            const auto& abilities = selectedUnit().abilities;
            assert(abilities.size() <= abilityControls_.size());
            for (int i = 0; i < static_cast<int>(abilities.size()); ++i)
            {
                const auto card = Layout::abilityCard(body, i);
                abilityControls_[i] = addDetailControl(card, [this, i] { openAbility(i); });
                recordAbilityCard(abilities[i], card);
            }
        }
        if (detailPages_.empty()) return;
        const auto frame = detailTextFrame();
        for (const auto& line : detailPages_[detailPage_])
        {
            for (const auto& mark : drawChessTermLine(line, frame.x + line.indentPixels, frame.y + line.y, panelTextColor(line.tone)))
            {
                auto* control = addDetailControl(mark.frame, chessGlossaryAction(*this, mark.frame, mark.topic));
                detailTargets_.push_back({mark.topic, control});
            }
        }
    }

    void drawDetails()
    {
        const auto frame = detailsFrame_;
        panel(frame.x, frame.y, frame.w, frame.h);
        if (!selected_)
        {
            return;
        }
        const auto identity = Layout::detailIdentity(frame);
        label(detailTitle_, 20, identity.x, identity.y, gold, identity.w);
        label(detailContext_, Type::metadata, identity.x, identity.y + 26, muted, identity.w);
        if (pinControl_)
        {
            const auto button = pinControl_->bounds();
            UIRenderer::getInstance()->drawRoundedRect(line, button.x, button.y, button.w, button.h, Spacing::controlCorner);
            controlButton(button, pinned_ ? "已固定" : "固定", 14, detailControlState(*pinControl_),
                pinned_ ? Icon::BookmarkFilled : Icon::Bookmark, pinned_ ? gold : muted, 16, pinned_ ? gold : muted);
        }
        for (const auto* card : abilityControls_)
        {
            if (!card) continue;
            const auto bounds = card->bounds();
            controlSurface(bounds, detailControlState(*card));
            UIRenderer::getInstance()->drawRoundedRect(line, bounds.x, bounds.y, bounds.w, bounds.h, Spacing::controlCorner);
        }
        if (abilityBack_)
            controlButton(abilityBack_->bounds(), "武學總覽", 15, detailControlState(*abilityBack_), Icon::Left, ink, 16);
        UIRenderer::getInstance()->draw(detailDrawing_);
        if (pageControls_[0])
        {
            const auto previous = pageControls_[0]->bounds();
            const auto next = pageControls_[1]->bounds();
            controlButton(previous, "", 14, detailControlState(*pageControls_[0]), Icon::Left, ink, 18);
            controlButton(next, "", 14, detailControlState(*pageControls_[1]), Icon::Right, ink, 18);
            const auto count = std::format("{}/{}", detailPage_ + 1, detailPages_.size());
            const int gap = next.x - previous.x - previous.w;
            label(count, 14, previous.x + previous.w + (gap - displayTextAdvance(count, 14)) / 2,
                previous.y + (previous.h - 14) / 2, muted, gap);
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
