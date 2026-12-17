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

    // The publish button still calls ShareLevelLayer::onShare; only its caption
    // changes, so nobody can accidentally skip the early upload choice.
    void relabelShareButton(ShareLevelLayer* layer) {
        if (!layer || !layer->m_buttonMenu) return;

        for (auto* child : CCArrayExt<CCNode*>(layer->m_buttonMenu->getChildren())) {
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
            if (isShare) sprite->m_label->setString("Next");
        }
    }

    void showError(std::string message) {
        (void)geode::createQuickPopup("Error", std::move(message), "OK", nullptr, nullptr);
    }

    // Set when the player has picked a mode; consumed by the second pass through
    // ShareLevelLayer::onShare, where the original call is made.
    bool g_decisionReady = false;
    bool g_earlyChosen = false;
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
        relabelShareButton(this);
        return true;
    }

    void onShare(CCObject* sender) {
        // Second pass: the player already picked a mode. The original publish call
        // has to happen right here, in the overridden function body, or Geode's
        // codegen leaves it pointing at this hook (the popup would just reopen).
        if (g_decisionReady) {
            g_decisionReady = false;
            const bool early = g_earlyChosen;
            g_earlyChosen = false;
            log::info("early: publishing level, early = {}", early);
            JLEarly::setPendingEarlyUpload(early);
            ShareLevelLayer::onShare(sender);
            return;
        }

        if (!m_level) {
            ShareLevelLayer::onShare(sender);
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
                    layer->decide(false);
                    return;
                }

                JLEarly::requestRoleCheck(currentUsername(), [self](JLEarly::RoleCheck result) {
                    auto* target = static_cast<JLShareLevelLayer*>(self.data());
                    if (!target || !target->getParent()) return;

                    switch (result) {
                        case JLEarly::RoleCheck::Granted:
                            target->decide(true);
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

    void decide(bool early) {
        g_earlyChosen = early;
        g_decisionReady = true;
        log::info("early: mode chosen, early = {}", early);

        // Go back through the hook instead of publishing from here: only the hook
        // body gets its ShareLevelLayer::onShare call redirected to the original.
        auto hook = &JLShareLevelLayer::onShare;
        (this->*hook)(nullptr);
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
