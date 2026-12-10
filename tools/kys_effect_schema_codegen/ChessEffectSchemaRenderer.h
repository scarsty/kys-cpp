#ifndef KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_RENDERER_H
#define KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_RENDERER_H

#include <array>
#include <expected>
#include <string>

namespace KysChess::EffectSchemaCodegen
{

struct RenderedSchemaFile
{
    std::string filename;
    std::string content;
};

using RenderedSchemaFiles = std::array<RenderedSchemaFile, 4>;

std::expected<RenderedSchemaFiles, std::string> renderChessEffectSchemas();

}

#endif // KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_RENDERER_H
