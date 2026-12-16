#include "BadgeRow.hpp"

#include <algorithm>
#include <iterator>

using namespace geode::prelude;

#if defined(GEODE_IS_WINDOWS) || defined(GEODE_IS_MACOS)
    #define JL_BADGES_HAS_HOVER 1
#endif

namespace {
    constexpr float kTooltipTextScale = 0.45f;
    constexpr float kTooltipPadX = 7.f;
    constexpr float kTooltipPadY = 4.f;
    constexpr float kTooltipGap = 4.f;
    constexpr float kClickTooltipSeconds = 2.5f;
    constexpr float kBadgeImageSize = 64.f;

    float worldScale(cocos2d::CCNode* node) {
        float scale = 1.f;
        for (auto* current = node; current; current = current->getParent()) scale *= current->getScale();
        return scale;
    }

    std::vector<JLBadges::BadgeRow*>& liveRows() {
        // Intentionally leaked: rows may be destroyed during static deinitialization.
        static auto* rows = new std::vector<JLBadges::BadgeRow*>();
        return *rows;
    }
}

namespace JLBadges {
    BadgeRow* BadgeRow::create(
        std::vector<BadgeDef const*> const& badges,
        CCNode* overlay,
        BadgeContext context
    ) {
        auto* row = new BadgeRow();
        if (row && row->init(badges, overlay, context)) {
            row->autorelease();
            return row;
        }
        CC_SAFE_DELETE(row);
        return nullptr;
    }

    BadgeRow::~BadgeRow() {
        auto& rows = liveRows();
        rows.erase(std::remove(rows.begin(), rows.end(), this), rows.end());
    }

    bool BadgeRow::init(std::vector<BadgeDef const*> const& badges, CCNode* overlay, BadgeContext context) {
        if (!CCMenu::init()) return false;
        if (badges.empty() || !overlay) return false;

        // CCLayer (and therefore CCMenu) ignores its anchor point by default, which
        // would offset the row by half its height. Use the anchor normally instead.
        this->ignoreAnchorPointForPosition(false);
        this->setTouchEnabled(true);

        m_overlay = overlay;
        m_context = context;

        for (auto const* def : badges) {
            auto* sprite = createBadgeSprite(*def);
            if (!sprite) continue;
            sprite->setAnchorPoint({0.5f, 0.5f});

            // The scaled sprite lives inside a box that the item sees as its normal image.
            // CCMenuItemSpriteExtra resets its own scale to 1 after a press, so scaling the
            // item itself made badges grow and stay big after being tapped.
            auto* holder = CCNode::create();
            if (!holder) continue;
            holder->setContentSize({kBadgeImageSize, kBadgeImageSize});
            holder->addChild(sprite);

            auto* item = CCMenuItemSpriteExtra::create(holder, this, menu_selector(BadgeRow::onBadgeClicked));
            if (!item) continue;
            item->setAnchorPoint({0.5f, 0.5f});
            this->addChild(item);

            m_items.push_back(item);
            m_sprites.push_back(sprite);
            m_badges.push_back(def);
        }

        if (m_items.empty()) return false;

        liveRows().push_back(this);
        this->applyLayout();
        this->schedule(schedule_selector(BadgeRow::updateHover), 0.f);
        return true;
    }

    void BadgeRow::setAnchorTarget(CCLabelBMFont* label, CCNode* host) {
        m_label = label;
        m_host = host;
        this->applyPosition();
    }

    void BadgeRow::applyLayout() {
        const auto& settings = badgeSettings();
        const float badgeSize = m_context == BadgeContext::Profile ? settings.profileSize : settings.commentSize;
        const float gap = settings.badgeGap;

        float x = 0.f;
        for (std::size_t i = 0; i < m_items.size(); i++) {
            auto* item = m_items[i];
            auto* sprite = m_sprites[i];
            if (!item || !sprite) continue;

            if (auto* holder = item->getNormalImage()) {
                holder->setContentSize({badgeSize, badgeSize});
                holder->setAnchorPoint({0.5f, 0.5f});
                holder->setPosition({badgeSize * 0.5f, badgeSize * 0.5f});
            }
            sprite->setScale(badgeSize / kBadgeImageSize);
            sprite->setPosition({badgeSize * 0.5f, badgeSize * 0.5f});
            item->setContentSize({badgeSize, badgeSize});
            item->setPosition({x + badgeSize * 0.5f, badgeSize * 0.5f});
            x += badgeSize + gap;
        }

        this->setContentSize({std::max(0.f, x - gap), badgeSize});
        this->setAnchorPoint({0.f, 0.5f});

        this->hideTooltip();
        this->applyPosition();
    }

    void BadgeRow::applyPosition() {
        if (!m_label || !m_host) return;
        auto* labelParent = m_label->getParent();
        if (!labelParent) return;

        const auto& settings = badgeSettings();
        const auto box = m_label->boundingBox(); // in the label parent's coordinates
        auto world = labelParent->convertToWorldSpace({box.getMaxX() + settings.labelGap, box.getMidY()});
        world.x += settings.offsetX;
        world.y += settings.offsetY;

        this->setScale(worldScale(labelParent) / worldScale(m_host));
        this->setPosition(m_host->convertToNodeSpace(world));
    }

    void BadgeRow::refreshAll() {
        // Copy, in case a callback removes a row while refreshing.
        const auto rows = liveRows();
        for (auto* row : rows) {
            if (row) row->applyLayout();
        }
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

        // Pages and comment cells settle their layout after the row is built, so
        // follow the label instead of trusting the position computed once.
        if (m_label && m_host && m_label->getParent()) {
            m_reanchorTimer -= dt;
            if (m_reanchorTimer <= 0.f) {
                m_reanchorTimer = 0.25f;
                this->applyPosition();
            }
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

    static void removeBadgesFrom(CCNode* overlay) {
        if (!overlay) return;
        // The page and comment cells are reused, so drop the previous badges first.
        if (auto* old = overlay->getChildByIDRecursive(kBadgeRowID)) old->removeFromParent();
        if (auto* old = overlay->getChildByIDRecursive(kBadgeTooltipID)) old->removeFromParent();
    }

    static BadgeRow* findRow(CCNode* overlay) {
        if (!overlay) return nullptr;
        return typeinfo_cast<BadgeRow*>(overlay->getChildByIDRecursive(kBadgeRowID));
    }

    static bool sameBadges(std::vector<BadgeDef const*> const& a, std::vector<BadgeDef const*> const& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); i++) {
            if (!a[i] || !b[i] || a[i]->id != b[i]->id) return false;
        }
        return true;
    }

    void attachBadgesToUsername(
        CCNode* overlay,
        CCLabelBMFont* usernameLabel,
        std::string const& username,
        BadgeContext context
    ) {
        if (!overlay || !usernameLabel || username.empty()) return;

        // A page or comment cell can be reused for another account; the badges of
        // the previous one then have to go. A reload of the same account keeps its
        // row, so the badges do not blink while the page refreshes itself.
        if (auto* old = findRow(overlay); old && old->getUsername() != username) {
            removeBadgesFrom(overlay);
        }

        // The response arrives later, so keep both nodes alive until then and only
        // attach the row if this label still shows the same text it was given.
        auto const* labelValue = usernameLabel->getString();
        std::string labelText = labelValue ? labelValue : username;

        overlay->retain();
        usernameLabel->retain();

        fetchBadges(username, [overlay, usernameLabel, username, labelText, context](BadgeList const& badges) {
            auto releaseNodes = [&] {
                overlay->release();
                usernameLabel->release();
            };

            auto stillSameUser = [&] {
                // Detached cells are fine: the row is added to the overlay and shows
                // up together with it. Only a label that moved on to another account
                // (or that is gone) stops us.
                if (!usernameLabel->getParent()) return false;
                auto const* label = usernameLabel->getString();
                if (!label || labelText != label) return false;

                // The label has to still belong to the page or cell we captured.
                for (auto* node = static_cast<CCNode*>(usernameLabel); node; node = node->getParent()) {
                    if (node == overlay) return true;
                }
                return false;
            };

            if (badges.empty() || !stillSameUser()) {
                // The GDPS is the source of truth: drop the stale row of this user.
                if (auto* old = findRow(overlay); old && old->getUsername() == username) {
                    old->removeFromParent();
                    if (auto* tooltip = overlay->getChildByIDRecursive(kBadgeTooltipID)) tooltip->removeFromParent();
                }
                releaseNodes();
                return;
            }

            if (auto* existing = findRow(overlay); existing && existing->getUsername() == username) {
                if (sameBadges(existing->getBadges(), badges)) {
                    // Same badges: just re-anchor, so a refresh does not rebuild the row.
                    if (auto* host = existing->getParent()) existing->setAnchorTarget(usernameLabel, host);
                    releaseNodes();
                    return;
                }
            }

            removeBadgesFrom(overlay);

            // CCMenu only accepts CCMenuItems as children, so the row cannot live inside a
            // menu. It also should not live inside a menu item, otherwise the item's
            // tint/callbacks would affect the badges. Host it on the first plain ancestor.
            auto* labelParent = usernameLabel->getParent();
            CCNode* host = nullptr;
            for (auto* parent = labelParent; parent; parent = parent->getParent()) {
                if (typeinfo_cast<CCMenu*>(parent) || typeinfo_cast<CCMenuItem*>(parent)) continue;
                host = parent;
                break;
            }
            if (!host) host = labelParent;

            auto* row = BadgeRow::create(badges, overlay, context);
            if (row) {
                row->setUsername(username);
                row->setID(kBadgeRowID);
                host->addChild(row, 50);
                row->setAnchorTarget(usernameLabel, host);
            }

            releaseNodes();
        });
    }
}
