#include "UISave.h"
#include "Button.h"
#include "ChessSaveFile.h"
#include "ChessTalent.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "DisplayText.h"
#include "ExternalJsonFileTransfer.h"
#include "GameSave.h"
#include "Save.h"
#include "UiControls.h"
#include "UiFlow.h"
#include "filefunc.h"

#include <format>

namespace
{
std::string slotTitle(int slot)
{
    return slot == Save::AutoSlot ? "自動檔" : std::format("進度{:02}", slot);
}
}    // namespace

UISave::UISave(Mode mode) : mode_(mode)
{
    setBackgroundPolicy(UiBackground::SceneOnly);
    setFocusNavigation(UiFocusDirection::Vertical);
    onBack(resultAction(-1));
    const int lastSlot = mode_ == Mode::Load ? Save::AutoSlot : 3;
    for (int i = 1; i <= lastSlot; ++i)
    {
        const int y = 128 + (i - 1) * 64;
        auto* rowGroup = addChild<UiFocusGroup>(UiFocusDirection::Horizontal);
        auto* button = rowGroup->addChild<UiRegion>(UiRect{ 176, y, 736, 60 });
        button->onClick([this, i](UiFlow ui)
            {
                return selectSlot(std::move(ui), i);
            });
        auto* exportBtn = rowGroup->addChild<UiRegion>(UiRect{ 920, y + 10, 88, 40 });
        exportBtn->onClick([this, i](UiFlow ui)
            {
                return exportSlot(std::move(ui), i);
            });
        auto* importBtn = rowGroup->addChild<UiRegion>(UiRect{ 1016, y + 10, 88, 40 });
        importBtn->onClick([this, i](UiFlow ui)
            {
                return importSlot(std::move(ui), i);
            });
        rowGroup->focusChild(0);
        slotRows_[i] = { button, exportBtn, importBtn };
    }
    if (slotRows_[1].main)
    {
        slotRows_[1].main->focus();
    }
    refreshDisplay();

    auto* back = addChild<Button>();
    back->setText("返回").setFlatStyle(120, 44).setFontSize(20).setFlatIcon(KysChess::ChessUiStyle::Icon::Left).setPosition(Engine::getInstance()->getUIWidth() - 152, 16);
    back->onClick(resultAction(-1));
}

void UISave::refreshDisplay()
{
    const int lastSlot = mode_ == Mode::Load ? Save::AutoSlot : 3;
    for (int i = 1; i <= lastSlot; ++i)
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
        slotDisplay_[i] = std::move(display);
        if (slotRows_[i].exportButton)
        {
            slotRows_[i].exportButton->setEnabled(!slotDisplay_[i].timestamp.empty());
        }
    }
}

void UISave::draw()
{
    using namespace KysChess::ChessUiStyle;
    page(mode_ == Mode::Save ? "儲存進度" : "載入進度", "選擇存檔，或直接匯出／匯入 JSON", Type::pageTitle);
    panel(160, 96, 960, 496);
    const int lastSlot = mode_ == Mode::Load ? Save::AutoSlot : 3;
    for (int i = 1; i <= lastSlot; ++i)
    {
        const int y = 148 + (i - 1) * 64;
        const auto& controls = slotRows_[i];
        const auto& row = *controls.main;
        auto state = row.interaction();
        state.hovered = state.hovered || state.focused;
        controlSurface(row.bounds(), state);
        label(slotTitle(i), 24,
            row.bounds().x + 14, row.bounds().y + (row.bounds().h - 24) / 2,
            ink, 170);
        label(slotDisplay_[i].status, 20,
            370, y,
            slotDisplay_[i].status == "空檔" ? muted : ink,
            240);
        label(slotDisplay_[i].timestamp, 16,
            630, y + 3, muted, 270);

        auto expState = controls.exportButton->interaction();
        expState.action = !expState.disabled;
        expState.quiet = expState.disabled;
        controlButton(controls.exportButton->bounds(), "匯出", Type::metadata, expState);

        auto impState = controls.importButton->interaction();
        impState.action = true;
        controlButton(controls.importButton->bounds(), "匯入", Type::metadata, impState);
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

UiTask<void> UISave::exportSlot(UiFlow ui, int slot)
{
    std::string payload;
    if (!Save::getInstance()->exportSlotJson(slot, payload))
    {
        co_await KysChess::showChessMessage(ui, std::format("{} 目前沒有可匯出的 JSON 存檔。", slotTitle(slot)));
        co_return;
    }
    const auto result = co_await ExternalJsonFileTransfer::exportJson(
        ui,
        std::format("{} 匯出 JSON", slotTitle(slot)),
        std::format("kys-save-{}.json", slot),
        payload);
    if (result.status == ExternalJsonTransferStatus::Error)
    {
        co_await KysChess::showChessMessage(ui, std::format("{} 匯出失敗。\n{}", slotTitle(slot), result.error));
    }
}

UiTask<void> UISave::importSlot(UiFlow ui, int slot)
{
    const auto transfer = co_await ExternalJsonFileTransfer::importJson(
        ui,
        std::format("{} 匯入 JSON", slotTitle(slot)));
    if (transfer.status == ExternalJsonTransferStatus::Cancelled)
    {
        co_return;
    }
    if (transfer.status == ExternalJsonTransferStatus::Error)
    {
        co_await KysChess::showChessMessage(ui, std::format("{} 匯入失敗。\n{}", slotTitle(slot), transfer.error));
        co_return;
    }
    if (!Save::getInstance()->importSlotJson(slot, transfer.text))
    {
        co_await KysChess::showChessMessage(ui,
            std::format("{} 匯入失敗，請確認內容是完整存檔或離線對戰 JSON。", slotTitle(slot)));
        co_return;
    }
    refreshDisplay();
}
