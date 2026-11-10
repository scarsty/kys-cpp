#pragma once
#include "Engine.h"
#include <string>

class Video
{
public:
    Video(Window* w);
    ~Video();
    int playVideo(const std::string& filename);

private:
    void* smallpot_ = nullptr;
};
