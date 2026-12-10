#ifndef KYS_SRC_GAME_SAVE_H
#define KYS_SRC_GAME_SAVE_H

#include "UiTask.h"

class UiFlow;

[[nodiscard]] UiTask<bool> loadGame(UiFlow& ui, int slot);
void saveGame(UiFlow& ui, int slot);

#endif // KYS_SRC_GAME_SAVE_H
