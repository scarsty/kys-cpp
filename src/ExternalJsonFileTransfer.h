#pragma once
#include "UiFlow.h"

#include <string>
#include <string_view>

enum class ExternalJsonTransferStatus
{
    Completed,
    Cancelled,
    Error,
};

struct ExternalJsonTransferResult
{
    ExternalJsonTransferStatus status = ExternalJsonTransferStatus::Cancelled;
    std::string text;
    std::string error;

    bool completed() const { return status == ExternalJsonTransferStatus::Completed; }
};

class ExternalJsonFileTransfer
{
public:
    [[nodiscard]] static UiTask<ExternalJsonTransferResult> importJson(UiFlow& ui, std::string_view title);
    [[nodiscard]] static UiTask<ExternalJsonTransferResult> exportJson(UiFlow& ui,
                                                                       std::string_view title,
                                                                       std::string_view suggestedFilename,
                                                                       std::string_view text);
};
