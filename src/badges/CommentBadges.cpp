#include <Geode/Geode.hpp>
#include <Geode/modify/CommentCell.hpp>

#include "BadgeRow.hpp"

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
        if (comment->m_userName.empty()) return;

        // Cells are reused by the table view, so remove the badges of the previous comment.
        if (auto* old = m_mainLayer->getChildByIDRecursive(kBadgeRowID)) old->removeFromParent();
        if (auto* old = m_mainLayer->getChildByIDRecursive(kBadgeTooltipID)) old->removeFromParent();

        auto* label = findLabelWithText(m_mainLayer, comment->m_userName);
        if (!label) return;

        const auto badges = badgesForUser(comment->m_accountID, comment->m_userName);
        attachBadgesToUsername(m_mainLayer, label, badges, kCommentBadgeSize, 3.f);
    }
};
