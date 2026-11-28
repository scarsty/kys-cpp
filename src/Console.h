#pragma once
#include "UiFlow.h"

class Console
{
public:
    [[nodiscard]] UiTask<void> run(UiFlow& ui);
};
