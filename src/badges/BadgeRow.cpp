#include "BadgeRow.hpp"

#include <algorithm>
#include <iterator>

using namespace geode::prelude;

#if defined(GEODE_IS_WINDOWS) || defined(GEODE_IS_MACOS)
    #define JL_BADGES_HAS_HOVER 1
#endif

namespace {
    constexpr float kItemGap = 2.f;
    constexpr float kTooltipTextScale = 0.45f;
    constexpr float kTooltipPadX = 7.f;
    constexpr float kTooltipPadY = 4.f;
    constexpr float kTooltipGap = 4.f;
    constexpr float kClickTooltipSeconds = 2.5f;

    float worldScale(cocos2d::CCNode* node) {
        float scale = 1.f;
        for (auto* current = node; current; current = current->getParent()) scale *= current->getScale();
        return scale;
    }
}

namespace JLBadges {
    BadgeRow* BadgeRow::create(std::vector<BadgeDef const*> const& badges, CCNode* overlay, float badgeSize) {
        auto* row = new BadgeRow();
        if (row && row->init(badges, overlay, badgeSize)) {
            row->autorelease();
            return row;
        }
        CC_SAFE_DELETE(row);
        return nullptr;
    }

    bool BadgeRow::init(std::vector<BadgeDef const*> const& badges, CCNode* overlay, float badgeSize) {
        if (!CCMenu::init()) return false;
        if (badges.empty() || !overlay) return false;

        // CCLayer (and therefore CCMenu) ignores its anchor point by default, which
        // would offset the row by half its height. Use the anchor normally instead.
        this->ignoreAnchorPointForPosition(false);
        this->setTouchEnabled(true);

        m_overlay = overlay;

        const float itemScale = badgeSize / 64.f; // all badge images are normalized to 64x64
        float x = 0.f;
        for (auto const* def : badges) {
            auto* sprite = createBadgeSprite(*def);
            if (!sprite) continue;

            // Put the scaled sprite inside a box of the final size and hand the box to the
            // item: CCMenuItemSpriteExtra resets its own scale to 1 after a press, so scaling
            // the item itself made badges grow and stay big after being tapped.
            sprite->setAnchorPoint({0.5f, 0.5f});
            sprite->setScale(itemScale);
            sprite->setPosition({badgeSize * 0.5f, badgeSize * 0.5f});

            auto* holder = CCNode::create();
            if (!holder) continue;
            holder->setContentSize({badgeSize, badgeSize});
            holder->addChild(sprite);

            auto* item = CCMenuItemSpriteExtra::create(holder, this, menu_selector(BadgeRow::onBadgeClicked));
            if (!item) continue;

            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({x + badgeSize * 0.5f, badgeSize * 0.5f});
            this->addChild(item);

            m_items.push_back(item);
            m_badges.push_back(def);
            x += badgeSize + kItemGap;
        }

        if (m_items.empty()) return false;

        this->setContentSize({x - kItemGap, badgeSize});
        this->setAnchorPoint({0.f, 0.5f});
        this->schedule(schedule_selector(BadgeRow::updateHover), 0.f);
        return true;
    }

    void BadgeRow::onBadgeClicked(CCObject* sender) {
        const auto it = std::find(m_items.begin(), m_items.end(), sender);
        if (it == m_items.end()) return;

        m_hideTimer = kClickTooltipSeconds;
        this->showTooltip(static_cast<std::size_t>(std::distance(m_items.begin(), it)));
    }

    void BadgeRow::updateHover(float dt) {
        if (m_hideTimer > 0.f) {
            m_hideTimer -= dt;
            if (m_hideTimer <= 0.f) this->hideTooltip();
        }

#ifdef JL_BADGES_HAS_HOVER
        if (!this->isRunning() || !this->isVisible()) return;

        const auto mouse = geode::cocos::getMousePos();
        const auto local = this->convertToNodeSpace(mouse);

        std::size_t hovered = static_cast<std::size_t>(-1);
        for (std::size_t i = 0; i < m_items.size(); i++) {
            auto* item = m_items[i];
            if (!item || !item->isVisible() || !item->isEnabled()) continue;
            if (item->boundingBox().containsPoint(local)) {
                hovered = i;
                break;
            }
        }

        if (hovered != static_cast<std::size_t>(-1)) {
            this->showTooltip(hovered);
        } else if (m_hideTimer <= 0.f) {
            this->hideTooltip();
        }
#endif
    }

    void BadgeRow::ensureTooltip() {
        if (m_tooltip) return;

        m_tooltip = CCNode::create();
        m_tooltip->setID(kBadgeTooltipID);
        m_tooltip->setVisible(false);

        m_tooltipBg = NineSlice::create("square02b_001.png");
        if (m_tooltipBg) {
            m_tooltipBg->setColor({24, 24, 28});
            m_tooltipBg->setOpacity(225);
            m_tooltipBg->setAnchorPoint({0.5f, 0.5f});
            m_tooltip->addChild(m_tooltipBg);
        }

        m_tooltipLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_tooltipLabel->setScale(kTooltipTextScale);
        m_tooltipLabel->setAnchorPoint({0.5f, 0.5f});
        m_tooltip->addChild(m_tooltipLabel);

        if (m_overlay) m_overlay->addChild(m_tooltip, 999);
    }

    void BadgeRow::showTooltip(std::size_t index) {
        if (index >= m_items.size() || index >= m_badges.size()) return;

        this->ensureTooltip();
        if (!m_tooltip || !m_overlay) return;

        if (m_shownIndex != index || !m_tooltip->isVisible()) {
            m_tooltipLabel->setString(std::string(m_badges[index]->name).c_str());
            m_shownIndex = index;
        }

        const float textW = m_tooltipLabel->getContentWidth() * m_tooltipLabel->getScale();
        const float textH = m_tooltipLabel->getContentHeight() * m_tooltipLabel->getScale();
        const float width = textW + kTooltipPadX * 2.f;
        const float height = textH + kTooltipPadY * 2.f;
        if (m_tooltipBg) m_tooltipBg->setContentSize({width, height});

        auto* item = m_items[index];
        const auto box = item->boundingBox(); // in this row's coordinates
        const auto topWorld = this->convertToWorldSpace({box.getMidX(), box.getMaxY()});
        const auto bottomWorld = this->convertToWorldSpace({box.getMidX(), box.getMinY()});

        auto pos = m_overlay->convertToNodeSpace(topWorld);
        pos.y += height * 0.5f + kTooltipGap;

        const float overlayH = m_overlay->getContentHeight();
        const float overlayW = m_overlay->getContentWidth();

        // If the tooltip does not fit above the badge, put it below instead.
        if (overlayH > 0.f && pos.y + height * 0.5f > overlayH - 2.f) {
            pos = m_overlay->convertToNodeSpace(bottomWorld);
            pos.y -= height * 0.5f + kTooltipGap;
        }

        if (overlayW > 0.f) {
            pos.x = std::clamp(pos.x, width * 0.5f + 2.f, overlayW - width * 0.5f - 2.f);
        }

        m_tooltip->setPosition(pos);
        m_tooltip->setVisible(true);
    }

    void BadgeRow::hideTooltip() {
        m_shownIndex = static_cast<std::size_t>(-1);
        if (m_tooltip) m_tooltip->setVisible(false);
    }

    void attachBadgesToUsername(
        CCNode* overlay,
        CCLabelBMFont* usernameLabel,
        std::vector<BadgeDef const*> const& badges,
        float badgeSize,
        float gap
    ) {
        if (!overlay || !usernameLabel || badges.empty()) return;

        auto* labelParent = usernameLabel->getParent();
        if (!labelParent) return;

        // CCMenu only accepts CCMenuItems as children, so the row cannot live inside a menu.
        // It also should not live inside a menu item, otherwise the item's tint/callbacks
        // would affect the badges. Host it on the first plain ancestor instead.
        CCNode* host = nullptr;
        for (auto* parent = labelParent; parent; parent = parent->getParent()) {
            if (typeinfo_cast<CCMenu*>(parent) || typeinfo_cast<CCMenuItem*>(parent)) continue;
            host = parent;
            break;
        }
        if (!host) host = labelParent;

        // The page and comment cells are reused, so drop the previous badges first.
        if (auto* old = overlay->getChildByIDRecursive(kBadgeRowID)) old->removeFromParent();
        if (auto* old = overlay->getChildByIDRecursive(kBadgeTooltipID)) old->removeFromParent();

        auto* row = BadgeRow::create(badges, overlay, badgeSize);
        if (!row) return;
        row->setID(kBadgeRowID);

        const auto box = usernameLabel->boundingBox(); // in the label's parent coordinates
        const auto world = labelParent->convertToWorldSpace({box.getMaxX() + gap, box.getMidY()});

        row->setPosition(host->convertToNodeSpace(world));
        row->setScale(worldScale(labelParent) / worldScale(host));

        host->addChild(row, 50);
    }
}
