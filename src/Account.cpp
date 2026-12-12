#include <Geode/Geode.hpp>
#include <Geode/modify/AccountRegisterLayer.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/LoadingCircle.hpp>
#include <Geode/utils/web.hpp>

using namespace geode::prelude;

// After a successful registration the game shows a "Created" alert that only talks about a
// confirmation email. On this GDPS the account instead has to be activated through the panel,
// so the alert is replaced with one that links there.
class $modify(JLAccountRegisterLayer, AccountRegisterLayer) {
    void registerAccountFinished() {
        // the original hides the loading spinner before showing its alert
        if (m_loadingCircle) {
            m_loadingCircle->setVisible(false);
        }

        auto alert = FLAlertLayer::create(
            this,
            "Created",
            "Аккаунт успешно <cg>создан</c>.\n<cr>АКТИВИРУЙТЕ</c> аккаунт, войдя в <cy>GDPS Panel</c>",
            "Not now",
            "Activate",
            320.f
        );
        if (!alert) return;

        // the game builds both alert buttons with the green background; "Not now" should be red
        if (alert->m_button1) {
            alert->m_button1->updateBGImage("GJ_button_06.png");
        }
        // the original alert is tagged 1; AccountRegisterLayer::FLAlert_Clicked relies on the tag
        // to close the register layer once a button is pressed
        alert->setTag(1);
        alert->show();
    }

    // "Activate" opens the panel where the account can be activated, then the original handler
    // closes the register layer exactly like it did for the old "OK" button.
    void FLAlert_Clicked(FLAlertLayer* layer, bool btn2) {
        if (btn2 && layer && layer->getTag() == 1) {
            utils::web::openLinkInBrowser("https://gdps.justland.fun/panel");
        }
        AccountRegisterLayer::FLAlert_Clicked(layer, btn2);
    }
};
