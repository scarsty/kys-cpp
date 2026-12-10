#ifndef KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_WRITER_H
#define KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_WRITER_H

#include "ChessEffectSchemaRenderer.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>

namespace KysChess::EffectSchemaCodegen
{

struct SchemaWriteResult
{
    std::size_t changedFiles{};
};

std::expected<SchemaWriteResult, std::string> writeChessEffectSchemas(
    const std::filesystem::path& outputDirectory,
    const RenderedSchemaFiles& files);

}

#endif // KYS_TOOLS_KYS_EFFECT_SCHEMA_CODEGEN_CHESS_EFFECT_SCHEMA_WRITER_H
