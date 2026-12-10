#ifndef KYS_SRC_CHESS_ASCII_BOARD_H
#define KYS_SRC_CHESS_ASCII_BOARD_H

#include "ChessGameContent.h"
#include "PreparedChessBattle.h"

namespace KysChess
{

class ChessAsciiBoard
{
public:
    static std::string render(
        const PreparedChessBattle& prepared,
        const ChessGameContent& content);
};

}

#endif // KYS_SRC_CHESS_ASCII_BOARD_H
