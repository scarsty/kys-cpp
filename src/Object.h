#ifndef KYS_SRC_OBJECT_H
#define KYS_SRC_OBJECT_H

#include "TextureManager.h"

enum class ObjectMaterial
{
    Water,
    Wood,
    Stone,
};

class Object
{
public:
    TextureWarpper* tex_ = nullptr;

    int can_walk_ = 0;
    ObjectMaterial material_ = ObjectMaterial::Stone;

    TextureWarpper* getTexture() { return tex_; }

    void calPropertyByTexture();
};

#endif // KYS_SRC_OBJECT_H
