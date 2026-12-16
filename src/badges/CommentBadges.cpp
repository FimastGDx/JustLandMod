#include <Geode/Geode.hpp>
#include <Geode/modify/CommentCell.hpp>

#include "BadgeRow.hpp"
#include "VanillaUI.hpp"

using namespace geode::prelude;
using namespace JLBadges;

static CCLabelBMFont* findLabelWithText(CCNode* root, std::string const& text) {
    if (!root || text.empty()) return nullptr;

    for (auto* child : CCArrayExt<CCNode*>(root->getChildren())) {
        if (!child) continue;

        if (auto* label = typeinfo_cast<CCLabelBMFont*>(child)) {
            if (auto const* value = label->getString(); value && text == value) return label;
        }

        if (auto* found = findLabelWithText(child, text)) return found;
    }
    return nullptr;
}

class $modify(JLCommentCell, CommentCell) {
    void loadFromComment(GJComment* comment) {
        CommentCell::loadFromComment(comment);

        if (!comment || !m_mainLayer || m_comment == nullptr) return;

        // GD draws its own moderator badge next to the nickname; the GDPS list
        // replaces it. Cells are reused, so this runs again for every comment.
        hideVanillaBadges(m_mainLayer);

        if (comment->m_userName.empty()) return;

        auto* label = findLabelWithText(m_mainLayer, comment->m_userName);
        if (!label) {
            // No nickname for this comment (e.g. a system or deleted one): the
            // badges left over from the previous user must not stay visible.
            if (auto* old = m_mainLayer->getChildByIDRecursive(kBadgeRowID)) old->removeFromParent();
            if (auto* old = m_mainLayer->getChildByIDRecursive(kBadgeTooltipID)) old->removeFromParent();
            return;
        }

        attachBadgesToUsername(m_mainLayer, label, comment->m_userName, BadgeContext::Comment);
    }
};
