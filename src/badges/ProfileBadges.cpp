#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>

#include "BadgeRow.hpp"

using namespace geode::prelude;
using namespace JLBadges;

class $modify(JLProfilePage, ProfilePage) {
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);

        if (!score || !m_usernameLabel || !m_mainLayer) return;
        if (score->m_userName.empty()) return;

        attachBadgesToUsername(m_mainLayer, m_usernameLabel, score->m_userName, BadgeContext::Profile);
    }
};
