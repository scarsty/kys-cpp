#ifndef KYS_SRC_CONSOLE_H
#define KYS_SRC_CONSOLE_H

#include "UiFlow.h"

class Console
{
public:
    [[nodiscard]] UiTask<void> run(UiFlow& ui);
};

#endif // KYS_SRC_CONSOLE_H
