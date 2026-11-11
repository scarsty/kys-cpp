#pragma once
#include "ChessSelectionScreen.h"
#include "UiFlow.h"

namespace KysChess
{
UiTask<int> runChessSelection(UiFlow& ui, ChessSelectionScreen& view);
}
