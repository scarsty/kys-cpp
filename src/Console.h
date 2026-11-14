#pragma once
#include "UiFlow.h"

class Console
{
public:
    [[nodiscard]] UiTask<void> run(UiFlow& ui);
    [[nodiscard]] static UiTask<void> runProjectileTrial(UiFlow& ui);
};
