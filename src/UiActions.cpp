#include "UiActions.h"
#include <exception>

std::uint64_t ui::nextInteractionId()
{
    static std::uint64_t next{ };
    if (++next == 0)
    {
        std::terminate();
    }
    return next;
}
