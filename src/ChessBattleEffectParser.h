#ifndef KYS_SRC_CHESS_BATTLE_EFFECT_PARSER_H
#define KYS_SRC_CHESS_BATTLE_EFFECT_PARSER_H

#include "ChessGameplayEffect.h"

namespace KysChess
{

bool parseMagicEffects(const YAML::Node& root, std::vector<ChessMagicEffectDefinition>& out, const std::string& context,
    const ChessDiagnosticSink& diagnostics = { });
bool loadMagicEffectsFile(const std::string& path, std::vector<ChessMagicEffectDefinition>& out,
    const ChessDiagnosticSink& diagnostics = { });

}    // namespace KysChess

#endif // KYS_SRC_CHESS_BATTLE_EFFECT_PARSER_H
