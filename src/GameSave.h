#pragma once

#include "UiTask.h"

class UiFlow;

[[nodiscard]] UiTask<bool> loadGame(UiFlow& ui, int slot);
void saveGame(UiFlow& ui, int slot);
