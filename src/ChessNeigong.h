#ifndef KYS_SRC_CHESS_NEIGONG_H
#define KYS_SRC_CHESS_NEIGONG_H

#include "ChessBattleEffectTypes.h"
#include "ChessDiagnostics.h"

#include <map>
#include <string>
#include <vector>

namespace KysChess
{

struct ChessItemDefinition;
struct ChessMagicDefinition;

struct NeigongDef
{
    int magicId;
    int itemId;
    int tier;
    std::string name;
    std::vector<EffectRule> rules;
    std::vector<GameplayEffect> effects;
};

struct NeigongConfig
{
    int additionalOptionCost = 4;
    int choiceCount = 3;
    std::map<int, std::vector<int>> tiersByBoss;
};

bool loadChessNeigong(
    const std::string& path,
    const std::map<int, ChessItemDefinition>& items,
    const std::map<int, ChessMagicDefinition>& magics,
    const ChessDiagnosticSink& diagnostics,
    NeigongConfig& config,
    std::vector<NeigongDef>& pool);

}    // namespace KysChess

#endif // KYS_SRC_CHESS_NEIGONG_H
