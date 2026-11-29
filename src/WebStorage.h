#pragma once
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <string>
#include <vector>

// Declare before the zip and database writers. Their destructors finish the files first.
struct WebStorageWrite
{
    std::vector<std::string> files;
    ~WebStorageWrite()
    {
        for (const auto& path : files)
            if (path.starts_with("/persist/"))
                EM_ASM(Module['queueStorageFile'](UTF8ToString($0)), path.c_str());
        EM_ASM(Module['flushStorage']());
    }
};

inline bool webStoragePending() { return EM_ASM_INT(return Module['storagePending']()); }
#endif
