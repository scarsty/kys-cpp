#pragma once
#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// Declare before the file writers so they finish before syncing IndexedDB.
struct FlushWebStorage
{
    ~FlushWebStorage() { EM_ASM(Module['flushStorage']()); }
};
#endif
