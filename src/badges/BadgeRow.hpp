#pragma once

#include "BadgeSettings.hpp"
#include "Badges.hpp"
#include <Geode/Geode.hpp>
#include <string>
#include <utility>

namespace JLBadges {
    enum class BadgeContext {
        Profile,
        Comment,
    };

    // A horizontal row of badge buttons. Shows the badge name above a badge on
    // mouse hover (desktop) and on tap/click (all platforms).
    class BadgeRow final : public cocos2d::CCMenu {
    public:
        static BadgeRow* create(
            std::vector<BadgeDef const*> const& badges,
            cocos2d::CCNode* overlay,
            BadgeContext context
        );
        ~BadgeRow() override;

        void updateHover(float dt);

        // Re-applies size and spacing from BadgeSettings to every live row.
        static void refreshAll();

        // Anchors the row to the right of a username label inside a host node.
        void setAnchorTarget(cocos2d::CCLabelBMFont* label, cocos2d::CCNode* host);

        // The account this row was built for, used to tell a reused page or
        // comment cell apart from a reload of the same user.
        std::string const& getUsername() const { return m_username; }
        void setUsername(std::string username) { m_username = std::move(username); }

        std::vector<BadgeDef const*> const& getBadges() const { return m_badges; }

    private:
        bool init(std::vector<BadgeDef const*> const& badges, cocos2d::CCNode* overlay, BadgeContext context);
        void onBadgeClicked(cocos2d::CCObject* sender);
        void ensureTooltip();
        void showTooltip(std::size_t index);
        void hideTooltip();
        void applyLayout();
        void applyPosition();

        BadgeContext m_context = BadgeContext::Profile;
        std::string m_username;
        std::vector<BadgeDef const*> m_badges;
        std::vector<CCMenuItemSpriteExtra*> m_items;
        std::vector<cocos2d::CCSprite*> m_sprites;
        cocos2d::CCNode* m_overlay = nullptr;
        cocos2d::CCLabelBMFont* m_label = nullptr;
        cocos2d::CCNode* m_host = nullptr;
        cocos2d::CCNode* m_tooltip = nullptr;
        cocos2d::CCLabelBMFont* m_tooltipLabel = nullptr;
        geode::NineSlice* m_tooltipBg = nullptr;
        float m_hideTimer = 0.f;
        float m_reanchorTimer = 0.f;
        std::size_t m_shownIndex = static_cast<std::size_t>(-1);
    };

    // Places a badge row right after a username label, using the badges the GDPS
    // reports for that account. A menu cannot host another menu, so the row is
    // added to the nearest plain (non-menu) ancestor instead. The result arrives
    // asynchronously; the row is only added if the label still shows that user.
    void attachBadgesToUsername(
        cocos2d::CCNode* overlay,
        cocos2d::CCLabelBMFont* usernameLabel,
        std::string const& username,
        BadgeContext context
    );
}
