#pragma once

#include <Geode/Geode.hpp>

using namespace geode::prelude;

// Builds a sprite from PNG bytes compiled into the binary.
// Mod resources are not packed into the .geode in this build, so images are embedded instead.
inline CCSprite* makeEmbeddedSprite(unsigned char const* data, size_t size) {
    auto image = new CCImage();
    image->autorelease();
    if (!image->initWithImageData(const_cast<unsigned char*>(data), static_cast<int>(size))) return nullptr;

    auto texture = new CCTexture2D();
    texture->autorelease();
    if (!texture->initWithImage(image)) return nullptr;

    return CCSprite::createWithTexture(texture);
}
