#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>

#include "BadgeRow.hpp"

using namespace geode::prelude;
using namespace JLBadges;

class $modify(JLProfilePage, ProfilePage) {
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);

        if (!score || !m_usernameLabel || !m_mainLayer) return;

        const auto badges = badgesForUser(score->m_accountID, score->m_userName);
        attachBadgesToUsername(m_mainLayer, m_usernameLabel, badges, kProfileBadgeSize, 5.f);
    }
};
