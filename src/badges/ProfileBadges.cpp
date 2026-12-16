#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>

#include "BadgeRow.hpp"
#include "VanillaUI.hpp"

using namespace geode::prelude;
using namespace JLBadges;

class $modify(JLProfilePage, ProfilePage) {
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);

        if (!m_usernameLabel) return;

        // GD's own moderator badge is replaced by the badge list from the GDPS.
        hideVanillaBadges(this);
        // And the stat info button moves out of the way of the badge row.
        moveStatInfoButtonLeft(this, m_usernameLabel);

        if (!score || !m_mainLayer || score->m_userName.empty()) return;

        attachBadgesToUsername(m_mainLayer, m_usernameLabel, score->m_userName, BadgeContext::Profile);
    }
};
