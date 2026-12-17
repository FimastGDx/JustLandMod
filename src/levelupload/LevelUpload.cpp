#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/ShareLevelLayer.hpp>
#include <Geode/ui/Popup.hpp>

#include <algorithm>
#include <cctype>

#include "EarlyAccess.hpp"

using namespace geode::prelude;

namespace {
    constexpr int kMinObjects = 100;

    std::string currentUsername() {
        auto* account = GJAccountManager::sharedState();
        return account ? account->m_username : std::string();
    }

    std::string toLower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return text;
    }

    ButtonSprite* findButtonSprite(CCNode* node) {
        if (!node) return nullptr;
        if (auto* button = typeinfo_cast<ButtonSprite*>(node)) return button;
        for (auto* child : CCArrayExt<CCNode*>(node->getChildren())) {
            if (auto* found = findButtonSprite(child)) return found;
        }
        return nullptr;
    }

    void showError(std::string message) {
        (void)geode::createQuickPopup("Error", std::move(message), "OK", nullptr, nullptr);
    }

    // The share button as the game created it. Publishing goes back through its
    // original handler so other mods' ShareLevelLayer hooks keep working.
    CCMenuItem* g_shareItem = nullptr;
    cocos2d::SEL_MenuHandler g_originalShare = nullptr;
}

class $modify(JLEditLevelLayer, EditLevelLayer) {
    void onShare(CCObject* sender) {
        if (m_level && static_cast<int>(m_level->m_objectCount) < kMinObjects) {
            showError("Для загрузки уровня в нём должно быть <cy>минимум</c> <cr>100</c> объектов");
            return;
        }
        EditLevelLayer::onShare(sender);
    }
};

class $modify(JLShareLevelLayer, ShareLevelLayer) {
    bool init(GJGameLevel* level) {
        if (!ShareLevelLayer::init(level)) return false;
        this->prepareShareButton();
        return true;
    }

    // The publish button is renamed to "Next" and its click is routed here, so
    // the upload only starts once the player picked a mode.
    void prepareShareButton() {
        if (!m_buttonMenu) return;

        for (auto* child : CCArrayExt<CCNode*>(m_buttonMenu->getChildren())) {
            auto* item = typeinfo_cast<CCMenuItem*>(child);
            if (!item) continue;

            auto* sprite = findButtonSprite(item);
            if (!sprite || !sprite->m_label) continue;

            bool isShare = item->m_pfnSelector == menu_selector(ShareLevelLayer::onShare);
            if (!isShare) {
                // Fall back to the caption in case the selector differs.
                auto const* text = sprite->m_label->getString();
                isShare = text && toLower(text).find("share") != std::string::npos;
            }
            if (!isShare) continue;

            g_shareItem = item;
            g_originalShare = item->m_pfnSelector;
            sprite->m_label->setString("Next");
            item->setTarget(this, menu_selector(JLShareLevelLayer::onNext));
            return;
        }

        log::warn("early: share button not found, keeping the vanilla upload flow");
    }

    void onNext(CCObject*) {
        if (!m_level) {
            this->publish(false);
            return;
        }

        // A leftover choice must not survive to the next upload.
        JLEarly::setPendingEarlyUpload(false);

        // The popup and the role request may outlive this call.
        Ref<ShareLevelLayer> self = this;
        (void)geode::createQuickPopup(
            "Upload level",
            "<cg>Upload Now</c> - уровень выкладывается сразу и доступен для всех.\n\n"
            "<ca>Upload Early</c> - в течение 24 часов уровень будет доступен только вам и тем, "
            "у кого есть привилегия <cd>Early Access</c>. Через 24 часа уровень станет доступен всем",
            "Upload Now",
            "Upload Early",
            [self](FLAlertLayer*, bool early) {
                auto* layer = static_cast<JLShareLevelLayer*>(self.data());
                if (!layer || !layer->getParent()) return;

                if (!early) {
                    layer->publish(false);
                    return;
                }

                JLEarly::requestRoleCheck(currentUsername(), [self](JLEarly::RoleCheck result) {
                    auto* target = static_cast<JLShareLevelLayer*>(self.data());
                    if (!target || !target->getParent()) return;

                    switch (result) {
                        case JLEarly::RoleCheck::Granted:
                            target->publish(true);
                            break;
                        case JLEarly::RoleCheck::Denied:
                            showError("Для загрузки с <cd>Early Access</c> нужна эта привилегия");
                            break;
                        default:
                            showError("Не удалось проверить роли игрока. Попробуйте ещё раз");
                            break;
                    }
                });
            },
            true,
            // Back / escape dismisses the popup without publishing anything.
            true
        );
    }

    void publish(bool early) {
        if (!this->getParent()) return;

        JLEarly::setPendingEarlyUpload(early);
        log::info("early: publishing level, early = {}", early);

        // Call the handler the game itself put on the button instead of the base
        // function: our mod must stay out of the ShareLevelLayer::onShare hook
        // chain, otherwise the call lands back in this mod (the popup reopens).
        if (g_shareItem && g_shareItem->getParent() == m_buttonMenu && g_originalShare != nullptr) {
            auto handler = g_originalShare;
            (this->*handler)(g_shareItem);
            return;
        }

        ShareLevelLayer::onShare(nullptr);
    }
};

class $modify(JLGameLevelManager, GameLevelManager) {
    void ProcessHttpRequest(std::string url, std::string params, std::string tag, GJHttpType type) {
        // The GDPS reads the early flag from this extra upload parameter.
        if (url.find("uploadGJLevel") != std::string::npos && JLEarly::consumePendingEarlyUpload()) {
            params += "&early=1";
        }
        GameLevelManager::ProcessHttpRequest(url, params, tag, type);
    }
};
