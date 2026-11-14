#pragma once
#include "ParticleSystem.h"

class ParticleExample : public ParticleSystem
{
public:
    ParticleExample() { }

    virtual ~ParticleExample() { }

    enum ParticleStyle
    {
        NONE,
        SNOW,
        RAIN,
    };

    ParticleStyle style_ = NONE;
    void setStyle(ParticleStyle style);
};
