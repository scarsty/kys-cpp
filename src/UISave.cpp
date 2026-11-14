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
        auto* button = addChild<Button>();
        button->setFontSize(24).setFlatStyle(928, 60).setPosition(176, 128 + (i - 1) * 64);
        button->setText(i == Save::AutoSlot ? "自動檔" : std::format("進度{:02}", i));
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
