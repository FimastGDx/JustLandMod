#pragma once

#include <Geode/Geode.hpp>

namespace JLEarly {
    // Placement of the "Early" tag, measured relative to the level name label.
    // The values are tuned in game with the debug panel and kept in early_layout.txt.
    struct TagLayout final {
        float sizeX = 39.f; // pill width in points
        float sizeY = 22.f; // pill height in points
        float posX = 4.f;   // gap between the end of the name and the left edge of the pill
        float posY = 0.f;   // vertical offset from the centre of the name
    };

    // Loads the layout on first use; without a saved file the size starts at the
    // one that fits the tag text.
    TagLayout& tagLayout();
    void saveTagLayout();

    // Rebuilds the tag on every level cell of the running scene.
    void refreshTags();

    // Builds the tag for a single cell. Lives next to the LevelCell hook.
    bool buildTag(cocos2d::CCNode* cell, std::string const& levelName);
}
