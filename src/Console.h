#pragma once
#include "UiTask.h"

class UiFlow;

class Console 
{
public:
    static UiTask<void> openConsole(UiFlow& ui);
};