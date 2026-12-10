#include "ChessUiCommon.h"
#include "ChessSelectionScreen.h"
#include "UIRenderer.h"
#include "UiFlow.h"

#include "Audio.h"
#include "Engine.h"
#include "Font.h"
#include "TextBox.h"
#include "ChessUiStyle.h"
#include "GameUtil.h"
#include "ChessPreparationModel.h"

#include <array>
#include <format>
#include <vector>

namespace KysChess
{

namespace
{

constexpr std::array<int, 20> kChessMusicIds = {0, 1, 2, 8, 9, 13, 14, 16, 18, 19, 20, 21, 23, 24, 25, 31, 59, 60, 61, 62};
constexpr std::array<int, 17> kBattleMusicIds = {3, 4, 5, 6, 7, 10, 17, 48, 53, 55, 70, 75, 79, 80, 84, 88, 90};

template <size_t N>
int pickRandomMusic(const std::array<int, N>& musicIds)
{
    static int lastPlayed = -1;

    int idx = rand() % musicIds.size();
    if (musicIds.size() > 1 && musicIds[idx] == lastPlayed)
    {
        idx = (idx + 1) % musicIds.size();
    }
    lastPlayed = musicIds[idx];
    return musicIds[idx];
}

template <size_t N>
bool containsMusicId(const std::array<int, N>& musicIds, int musicId)
{
    for (int value : musicIds)
    {
        if (value == musicId)
        {
            return true;
        }
    }
    return false;
}

}    // namespace

[[nodiscard]] UiTask<void> showChessMessage(UiFlow& ui, const std::string& text, int fontSize,
    bool highlightValues, UiBackground background)
{
    class Message : public DismissibleTextBox
    {
    public:
        bool highlightValues{ };

    private:
        void drawRow(const std::string& row, int size, int x, int y) const
        {
            using namespace ChessUiStyle;
            std::size_t drawn{};
            const auto drawThrough = [&](std::size_t end, Color color) {
                const auto text = row.substr(drawn, end - drawn);
                Font::getInstance()->draw(text, size, x, y, color);
                x += displayTextWidth(text) * size / 2;
                drawn = end;
            };
            if (highlightValues)
            {
                for (auto start = row.find_first_of("0123456789"); start != std::string::npos;)
                {
                    auto end = row.find_first_not_of("0123456789", start);
                    if (end == std::string::npos) end = row.size();
                    const bool money = start > 0 && row[start - 1] == '$';
                    const auto suffix = std::string_view(row).substr(end);
                    const bool progress = suffix.starts_with("關") || suffix.starts_with("場") || suffix.starts_with("勝");
                    if (money || progress)
                    {
                        auto begin = money ? start - 1 : start;
                        if (money && begin > 0 && row[begin - 1] == '+') --begin;
                        drawThrough(begin, ink);
                        drawThrough(end, money ? gold : context);
                    }
                    start = row.find_first_of("0123456789", end);
                }
            }
            drawThrough(row.size(), ink);
        }

        void draw() override
        {
            using namespace ChessUiStyle;
            auto* engine = Engine::getInstance();
            Color backdrop{ 18, 17, 16, 160 };
            if (backgroundPolicy() == UiBackground::None) backdrop.a = 255;
            UIRenderer::getInstance()->fillColor(backdrop, 0, 0, engine->getUIWidth(), engine->getUIHeight());
            const int size = std::min(font_size_, 26);
            const auto rows = wrapLines(text_, 64);
            const int height = static_cast<int>(rows.size()) * (size + 10) + 108;
            const int top = (engine->getUIHeight() - height) / 2;
            const int left = (engine->getUIWidth() - 920) / 2;
            panel(left, top, 920, height);
            int y = top + 32;
            for (const auto& row : rows)
            {
                drawRow(row, size, left + 32, y);
                y += size + 10;
            }
            UIRenderer::getInstance()->fillColor(line, left + 32, y + 8, 856, 1);
            Font::getInstance()->draw("輕觸或按確認繼續", 18, left + 32, y + 28, muted);
        }
    };

    Message box;
    box.setBackgroundPolicy(background);
    box.highlightValues = highlightValues;
    box.setText(text)
        .setFontSize(fontSize)
        .setPosition((Engine::getInstance()->getUIWidth() - fontSize * Font::getTextDrawSize(text) / 2) / 2,
            Engine::getInstance()->getUIHeight() / 2);
    co_await ui.run(box);
}

[[nodiscard]] UiTask<int> runChessChoiceMenu(UiFlow& ui, const std::string& title, const std::vector<std::string>& choices,
                                             ChessChoiceStyle style, ChessSelectionPosition* position, const std::string& description)
{
    std::vector<ChessSelectionItem> items;
    for (const auto& choice : choices)
        items.push_back({.title = choice});
    ChessSelectionScreen menu(title, std::move(items));
    menu.setCommandMode(true);
    menu.setCompactChoices(choices.size() <= 4);
    if (style != ChessChoiceStyle::Options)
        menu.setConfirmation(style == ChessChoiceStyle::DestructiveConfirmation);
    menu.setActionLabel("確認");
    menu.setHeaderNote(description);
    if (position)
    {
        menu.restorePosition(*position);
    }
    const int result = co_await ui.run(menu);
    if (position)
    {
        *position = menu.position();
    }
    co_return result;
}

namespace
{
ChessSelectionItem comboOverviewItem(const ChessComboBrowseData& source, const ChessComboMetadata& metadata,
    std::span<const int> deployedRoles = {}, const std::string& bonusNote = {})
{
    using namespace ChessUiStyle;
    const auto& content = *source.content;
    const auto* state = source.state;
    const auto found = std::ranges::find(content.combos(), metadata.comboId, &ComboDef::id);
    assert(found != content.combos().end());
    const auto& combo = *found;
    ChessSelectionItem item{
        .title = combo.name, .subtitle = metadata.active ? "已啟動" : "未啟動",
        .badge = metadata.progressCount,
        .image = {"chess-synergies", combo.iconId}, .accent = metadata.active ? positive : muted,
    };
    item.comboSource = [source] { return source; };
    ChessOverviewColumn members{.width = 256};
    members.rows.push_back({"成員 · 出戰標記 ✓", gold, true});
    auto memberRoleIds = combo.memberRoleIds;
    const int convertedRoleId = state ? state->backboneConvertedRoleId : -1;
    const auto battleUnitFor = [&](int roleId) {
        const ChessPreparedBattleUnitAnalysis* member{};
        for (const auto& unit : source.units)
            if (unit.team == source.team && unit.roleId == roleId && (!member || unit.star > member->star))
                member = &unit;
        return member;
    };
    const auto tierFor = [&](int id) {
        const auto* unit = battleUnitFor(id);
        return unit ? unit->tier : content.effectiveTier(id, convertedRoleId);
    };
    std::ranges::stable_sort(memberRoleIds, {}, tierFor);
    for (const int id : memberRoleIds)
    {
        const auto* battleUnit = battleUnitFor(id);
        const bool deployed = battleUnit || std::ranges::contains(deployedRoles, id);
        if (!std::ranges::contains(content.poolRoleIds(), id) && !deployed) continue;
        const auto* role = content.role(id);
        const int tier = tierFor(id);
        members.rows.push_back({.text = std::format("{} · {}費{}", role->Name, tier, deployed ? " ✓" : ""),
            .color = chessPieceTierColor(tier),
            .inspect = [&content, state, id, battleUnit, combos = source.combos] {
                if (battleUnit)
                {
                    auto member = buildChessBattleCharacterPresentation(content, *battleUnit, combos);
                    member.showCost = true;
                    return member;
                }
                if (state)
                    return buildChessCharacterPresentation(content, *state, id, 1, -1, ChessCharacterContext::RunPool);
                return buildChessCharacterPresentation(content, ChessSessionState{}, id);
            }});
    }
    ChessOverviewColumn effects{.width = 664};
    if (combo.starSynergyBonus) effects.rows.push_back({"★ 星級計點 · 每多一星增加一點", gold, true});
    if (!bonusNote.empty()) effects.rows.push_back({bonusNote, context, true});
    for (const auto& threshold : metadata.thresholds)
    {
        effects.rows.push_back({std::format("{}點 · {} · {}", threshold.requiredCount, threshold.name,
            threshold.active ? "已啟動" : "未啟動"), threshold.active ? positive : gold, true});
        for (const auto& line : panelTextRowsForEffectDescription(threshold.effects))
            effects.rows.push_back({.text = line.text, .color = ink, .terms = line.terms, .glossary = line.glossary});
    }
    item.overview = {std::move(members), std::move(effects)};
    return item;
}

[[nodiscard]] UiTask<void> runComboOverview(UiFlow& ui, std::vector<ChessSelectionItem> items, int selected, const std::string& title,
    std::vector<ChessSelectionHeaderTab> headerTabs = {}, std::optional<int>* selectedHeaderTab = nullptr)
{
    ChessSelectionScreen screen(title, std::move(items));
    screen.setOverviewMode();
    screen.setBrowseOnly(true);
    screen.setSelectedItem(selected);
    if (!headerTabs.empty())
    {
        screen.setHeaderTabs(std::move(headerTabs));
    }
    co_await ui.run(screen);
    if (selectedHeaderTab)
    {
        *selectedHeaderTab = screen.selectedHeaderTab();
    }
}
}

[[nodiscard]] UiTask<void> showChessComboOverview(UiFlow& ui, const ChessGameContent& content, const ChessSessionState& state, int comboId,
    std::vector<ChessSelectionHeaderTab> headerTabs, std::optional<int>* selectedHeaderTab)
{
    const ChessComboBrowseData source{ .content = &content, .state = &state };
    std::vector<ChessSelectionItem> items;
    std::vector<int> deployedRoles;
    for (const auto& [id, piece] : state.roster) if (piece.deployed) deployedRoles.push_back(piece.roleId);
    int selected{};
    for (const auto& row : chessPreparationCombos(state, content))
    {
        const auto& combo = *row.definition;
        if (std::ranges::none_of(combo.memberRoleIds, [&](int role) { return std::ranges::contains(content.poolRoleIds(), role); })) continue;
        if (combo.id == comboId) selected = static_cast<int>(items.size());
        const auto metadata = chessComboMetadata(content, combo, row.progress.physicalCount, row.progress.effectiveCount,
            row.progress.activeThresholdIndex, row.progress.nextThresholdIndex, row.progress.contributions,
            EffectDescriptionStyle::Full, row.progress.requiredCounts);
        const auto bonusNote = state.selectedTalentComboId == combo.id
            ? std::format("合縱 · 永久 +{}點", content.balance().talent(state.talent).selectedComboBonus) : std::string{};
        auto item = comboOverviewItem(source, metadata, deployedRoles, bonusNote);
        items.push_back(std::move(item));
    }
    co_await runComboOverview(ui, std::move(items), selected, headerTabs.empty() ? "羈絆一覽" : "圖鑑",
        std::move(headerTabs), selectedHeaderTab);
}

[[nodiscard]] UiTask<void> showChessComboOverview(UiFlow& ui, const ChessComboBrowseData& source, int comboId)
{
    const auto selected = std::ranges::find(source.combos, comboId, &ChessComboMetadata::comboId);
    if (selected == source.combos.end())
    {
        const auto& definitions = source.content->combos();
        const auto requested = std::ranges::find(definitions, comboId, &ComboDef::id);
        assert(requested != definitions.end());
        co_await showChessMessage(ui, std::format("{}尚未啟動「{}」",
            source.team == 0 ? "我方" : "敵方", requested->name));
        co_return;
    }

    std::vector<ChessSelectionItem> items;
    for (const auto& combo : source.combos)
    {
        items.push_back(comboOverviewItem(source, combo));
    }
    co_await runComboOverview(ui, std::move(items), static_cast<int>(selected - source.combos.begin()), source.title);
}

void playChessUpgradeSound()
{
    Audio::getInstance()->playESound(72);
}

int getRandomChessMusic()
{
    return pickRandomMusic(kChessMusicIds);
}

int getRandomBattleMusic()
{
    return pickRandomMusic(kBattleMusicIds);
}

bool isChessSceneMusic(int musicId)
{
    return containsMusicId(kChessMusicIds, musicId);
}

}    // namespace KysChess
