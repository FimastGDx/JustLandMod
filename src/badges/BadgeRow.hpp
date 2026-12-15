#pragma once

#include "Badges.hpp"
#include <Geode/Geode.hpp>

namespace JLBadges {
    // A horizontal row of badge buttons. Shows the badge name above a badge on
    // mouse hover (desktop) and on tap/click (all platforms).
    class BadgeRow final : public cocos2d::CCMenu {
    public:
        static BadgeRow* create(std::vector<BadgeDef const*> const& badges, cocos2d::CCNode* overlay, float badgeSize);

        void updateHover(float dt);
    private:
        bool init(std::vector<BadgeDef const*> const& badges, cocos2d::CCNode* overlay, float badgeSize);
        void onBadgeClicked(cocos2d::CCObject* sender);
        void ensureTooltip();
        void showTooltip(std::size_t index);
        void hideTooltip();

        std::vector<BadgeDef const*> m_badges;
        std::vector<cocos2d::CCMenuItemSpriteExtra*> m_items;
        cocos2d::CCNode* m_overlay = nullptr;
        cocos2d::CCNode* m_tooltip = nullptr;
        cocos2d::CCLabelBMFont* m_tooltipLabel = nullptr;
        geode::NineSlice* m_tooltipBg = nullptr;
        float m_hideTimer = 0.f;
        std::size_t m_shownIndex = static_cast<std::size_t>(-1);
    };

    // Places a badge row right after a username label. A menu cannot host another
    // menu, so the row is added to the nearest plain (non-menu) ancestor instead.
    void attachBadgesToUsername(
        cocos2d::CCNode* overlay,
        cocos2d::CCLabelBMFont* usernameLabel,
        std::vector<BadgeDef const*> const& badges,
        float badgeSize,
        float gap
    );
}
