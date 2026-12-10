#ifndef KYS_SRC_CHESS_PRESENTATION_HELPERS_H
#define KYS_SRC_CHESS_PRESENTATION_HELPERS_H

#include "Color.h"

#include <cstdint>

namespace KysChess
{

enum class Difficulty : std::uint8_t;

Color chessPieceTierColor(int tier);
Color chessRewardTierColor(int tier);
Color chessEquipmentTypeColor(int equipType);
const char* chessDifficultyDisplayName(Difficulty difficulty);

}

#endif // KYS_SRC_CHESS_PRESENTATION_HELPERS_H
