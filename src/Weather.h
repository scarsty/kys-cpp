#pragma once
#include "ParticleExample.h"
#include "RunNode.h"

class Weather : public RunNode
{
private:
    ParticleExample particle_;

    int slash_ = 0;
    bool rendered_by_map_ = false;

public:
    void draw() override;

    void backRun() override;

    static std::shared_ptr<Weather>& getInstance()
    {
        static auto w = std::make_shared<Weather>();
        return w;
    }

    void setWeather(bool north, int rain_count);
    void setRenderedByMap(bool value) { rendered_by_map_ = value; }

    void setSlash(int s) { slash_ = s; }
};
