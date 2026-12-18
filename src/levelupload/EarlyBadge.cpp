#include <Geode/Geode.hpp>
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/LevelCell.hpp>
#include <Geode/utils/file.hpp>

#include <sstream>
#include <string>
#include <vector>

#include "EmbeddedImage.hpp"
#include "EarlyAccess.hpp"
#include "IntroAssets.hpp"

using namespace geode::prelude;

namespace {
    constexpr char const* kEarlyBadgeID = "jl-early-level-badge";
    constexpr float kTextScale = 0.4f;

    // Placement of the "Early" tag, measured relative to the level name label.
    // These are the values that looked right in game; an early_layout.txt in the
    // mod's save directory still overrides them.
    struct TagLayout final {
        float sizeX = 48.f; // pill width in points
        float sizeY = 14.f; // pill height in points
        float posX = 33.f;  // gap between the end of the name and the left edge of the pill
        float posY = 5.f;   // vertical offset from the centre of the name
    };

    TagLayout& tagLayout() {
        static TagLayout layout = [] {
            auto loaded = TagLayout();

            auto const path = Mod::get()->getSaveDir() / "early_layout.txt";
            auto const data = file::readString(path).unwrapOr("");
            if (data.empty()) return loaded;

            std::istringstream in(data);
            std::vector<float> values;
            for (float value = 0.f; in >> value && values.size() < 4;) values.push_back(value);

            if (values.size() != 4) {
                log::warn("early tag: could not parse layout '{}'", data);
                return loaded;
            }

            loaded.sizeX = values[0];
            loaded.sizeY = values[1];
            loaded.posX = values[2];
            loaded.posY = values[3];
            log::info("early tag: layout {}", data);
            return loaded;
        }();
        return layout;
    }

    CCLabelBMFont* findLabelWithText(CCNode* root, std::string const& text) {
        if (!root || text.empty()) return nullptr;

        for (auto* child : CCArrayExt<CCNode*>(root->getChildren())) {
            if (!child) continue;

            if (auto* label = typeinfo_cast<CCLabelBMFont*>(child)) {
                if (auto const* value = label->getString(); value && text == value) return label;
            }

            if (auto* found = findLabelWithText(child, text)) return found;
        }
        return nullptr;
    }

    // A white rounded rectangle, tinted per layer. GD's own button art is already
    // shaded, which muddies any tint, so the badge carries its own flat texture.
    CCTexture2D* pillTexture() {
        static CCTexture2D* texture = []() -> CCTexture2D* {
            auto* sprite = makeEmbeddedSprite(EARLY_PILL_PNG, sizeof(EARLY_PILL_PNG));
            if (!sprite) return nullptr;

            auto* tex = sprite->getTexture();
            if (!tex) return nullptr;

            tex->retain(); // lives as long as the process, like the badge textures
            return tex;
        }();
        return texture;
    }

    CCSprite* createPill(float width, float height, cocos2d::ccColor3B color) {
        auto* texture = pillTexture();
        if (!texture) return nullptr;

        auto* sprite = CCSprite::createWithTexture(texture);
        if (!sprite) return nullptr;

        auto const size = sprite->getContentSize();
        if (size.width <= 0.f || size.height <= 0.f) return nullptr;

        sprite->setScaleX(width / size.width);
        sprite->setScaleY(height / size.height);
        sprite->setColor(color);
        sprite->setAnchorPoint({0.5f, 0.5f});
        return sprite;
    }
}

class $modify(JLListGameLevelManager, GameLevelManager) {
    // Lists are parsed here, so the early marker is read before the cells are
    // created; the server sends it only to viewers allowed to see the level.
    void onGetOnlineLevelsCompleted(std::string response, std::string tag) {
        JLEarly::scanLevelList(response);
        GameLevelManager::onGetOnlineLevelsCompleted(std::move(response), std::move(tag));
    }
};

class $modify(JLLevelCell, LevelCell) {
    void loadFromLevel(GJGameLevel* level) {
        LevelCell::loadFromLevel(level);

        if (auto* old = this->getChildByIDRecursive(kEarlyBadgeID)) old->removeFromParent();
        if (!level) return;
        if (!JLEarly::isEarly(static_cast<int>(level->m_levelID))) return;

        this->addEarlyBadge(level->m_levelName);
    }

    // Marks a level that is still inside its 24 hour early access window.
    bool addEarlyBadge(std::string const& levelName) {
        auto* label = findLabelWithText(this, levelName);
        if (!label || !label->getParent()) return false;

        auto const& layout = tagLayout();
        auto const width = layout.sizeX;
        auto const height = layout.sizeY;

        auto* holder = CCNode::create();
        holder->setID(kEarlyBadgeID);
        holder->setContentSize({width, height});
        holder->setAnchorPoint({0.5f, 0.5f});

        // Flat purple fill inside a thin light rim.
        if (auto* rim = createPill(width + 2.5f, height + 2.5f, {186, 150, 226})) holder->addChild(rim, -2);
        if (auto* fill = createPill(width, height, {104, 58, 158})) holder->addChild(fill, -1);

        if (auto* text = CCLabelBMFont::create("Early", "bigFont.fnt")) {
            text->setScale(kTextScale);
            text->setColor({232, 176, 240});
            text->setAnchorPoint({0.5f, 0.5f});
            text->setPosition({0.f, 0.5f});
            holder->addChild(text);
        }

        auto const box = label->boundingBox();
        holder->setPosition({box.getMaxX() + layout.posX + width * 0.5f, box.getMidY() + layout.posY});
        label->getParent()->addChild(holder, 50);
        return true;
    }
};
