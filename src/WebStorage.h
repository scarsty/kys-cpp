#pragma once
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <vector>

// Declare before the zip and database writers. Their destructors finish the files first.
class WebStorageWrite
{
public:
    std::string track(std::string path)
    {
        if (path.starts_with("/persist/")) { files_.push_back(path); }
        return path;
    }

    ~WebStorageWrite()
    {
        for (const auto& path : files_)
            EM_ASM(Module['queueStorageFile'](UTF8ToString($0)), path.c_str());
        EM_ASM(Module['flushStorage']());
    }

private:
    std::vector<std::string> files_;
};

inline bool webStoragePending() { return EM_ASM_INT(return Module['storagePending']()); }
#else
struct WebStorageWrite
{
    std::string track(std::string path) const { return path; }
};
#endif
