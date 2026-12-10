#ifndef KYS_SRC_PARTICLE_EXAMPLE_H
#define KYS_SRC_PARTICLE_EXAMPLE_H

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

#endif // KYS_SRC_PARTICLE_EXAMPLE_H
