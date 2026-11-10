#pragma once
#include "ChessSelectionScreen.h"
#include "UiFlow.h"

namespace KysChess
{
// 保持選擇畫面掛載，讓擁有流程的協程處理確認與提交。
class ChessSelection
{
public:
    ChessSelection(UiFlow& ui, ChessSelectionScreen& view) : ui_(ui), view_(view), screen_(ui.show(view))
    {
        view.prepare();
    }

    [[nodiscard]] UiTask<int> choose();

private:
    UiFlow& ui_;
    ChessSelectionScreen& view_;
    UiPresentation screen_;
};

UiTask<int> runChessSelection(UiFlow& ui, ChessSelectionScreen& view);

inline UiTask<int> runChessSelection(UiFlow& ui, std::shared_ptr<ChessSelectionScreen> view)
{
    co_return co_await runChessSelection(ui, *view);
}
}    //namespace KysChess
