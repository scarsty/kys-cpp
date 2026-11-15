#include "UISave.h"
#include "Button.h"
#include "ChessSaveFile.h"
#include "ChessTalent.h"
#include "ChessUiStyle.h"
#include "DisplayText.h"
#include "GameSave.h"
#include "Save.h"
#include "UiFlow.h"
#include "filefunc.h"

UISave::UISave(Mode mode) : mode_(mode)
{
    setBackgroundPolicy(UiBackground::SceneOnly);
    setFocusNavigation(UiFocusDirection::Vertical);
    onBack(resultAction(-1));
    auto get_slot_display = [](int i) -> SlotDisplay
    {
        auto filename = Save::getInstance()->getFilename(i);
        SlotDisplay display{ .timestamp = filefunc::getFileTime(filename) };
        display.status = display.timestamp.empty() ? "空檔" : "已儲存";
        if (const auto slot = KysChess::readChessSaveSlotFile(filename))
        {
            const auto talent = KysChess::parseChessTalent(slot->checkpoint.replay.header.talent);
            if (talent)
            {
                display.status = std::format("{} · 第{}關", KysChess::chessTalentName(*talent), slot->checkpoint.state.fight + 1);
            }
        }
        return display;
    };
    const int lastSlot = mode_ == Mode::Load ? Save::AutoSlot : 3;
    for (int i = 1; i <= lastSlot; ++i)
    {
        slotDisplay_[i] = get_slot_display(i);
        auto* button = addChild<UiRegion>(UiRect{ 176, 128 + (i - 1) * 64, 928, 60 });
        onClick(*button, [this, i](UiFlow ui)
            {
                return selectSlot(std::move(ui), i);
            });
    }

    auto* back = addChild<Button>();
    back->setText("返回").setFlatStyle(120, 44).setFontSize(20).setFlatIcon(KysChess::ChessUiStyle::Icon::Left).setPosition(Engine::getInstance()->getUIWidth() - 152, 16);
    onClick(*back, resultAction(-1));
}

void UISave::draw()
{
    KysChess::ChessUiStyle::page(mode_ == Mode::Save ? "儲存進度" : "載入進度", "選擇存檔",
        KysChess::ChessUiStyle::Type::pageTitle);
    KysChess::ChessUiStyle::panel(160, 96, 960, 496);
    for (int i = 1; i <= Save::AutoSlot; ++i)
    {
        if (mode_ == Mode::Save && i == Save::AutoSlot)
        {
            continue;
        }
        const int y = 148 + (i - 1) * 64;
        const auto& row = static_cast<const UiRegion&>(*getChilds()[i - 1]);
        auto state = row.interaction();
        state.hovered = state.hovered || state.focused;
        KysChess::ChessUiStyle::controlSurface(row.bounds(), state);
        KysChess::ChessUiStyle::label(i == Save::AutoSlot ? "自動檔" : std::format("進度{:02}", i), 24,
            row.bounds().x + 14, row.bounds().y + (row.bounds().h - 24) / 2,
            KysChess::ChessUiStyle::ink, 210);
        KysChess::ChessUiStyle::label(slotDisplay_[i].status, 20,
            420, y,
            slotDisplay_[i].status == "空檔" ? KysChess::ChessUiStyle::muted : KysChess::ChessUiStyle::ink,
            260);
        KysChess::ChessUiStyle::label(slotDisplay_[i].timestamp, 18,
            744, y + 2, KysChess::ChessUiStyle::muted, 340);
    }
}

UiTask<void> UISave::selectSlot(UiFlow ui, int selection)
{
    if (mode_ == Mode::Load)
    {
        if (co_await loadGame(ui, selection))
        {
            co_await complete(selection);
        }
    }
    else
    {
        saveGame(ui, selection);
        co_await complete(selection);
    }
}
