#include "EarlyTagLayout.hpp"

#include <Geode/utils/file.hpp>

#include <sstream>
#include <vector>

#include "EarlyAccess.hpp"

using namespace geode::prelude;

namespace JLEarly {
    namespace {
        asp::fs::Path layoutPath() {
            return Mod::get()->getSaveDir() / "early_layout.txt";
        }

        // Size that fits the tag text, used until the layout is tuned in game.
        TagLayout fitToText() {
            TagLayout layout;
            if (auto* probe = CCLabelBMFont::create("Early", "bigFont.fnt")) {
                probe->setScale(0.4f);
                layout.sizeX = probe->getContentWidth() * probe->getScale() + 15.f;
                layout.sizeY = probe->getContentHeight() * probe->getScale() + 9.f;
            }
            return layout;
        }

        void collectCells(CCNode* node, std::vector<CCNode*>& out) {
            if (!node) return;

            if (typeinfo_cast<LevelCell*>(node)) out.push_back(node);
            for (auto* child : CCArrayExt<CCNode*>(node->getChildren())) collectCells(child, out);
        }
    }

    TagLayout& tagLayout() {
        static TagLayout layout = [] {
            auto loaded = fitToText();

            auto const data = file::readString(layoutPath()).unwrapOr("");
            if (data.empty()) return loaded;

            std::istringstream in(data);
            std::vector<float> values;
            for (float value = 0.f; in >> value && values.size() < 4;) values.push_back(value);

            if (values.size() != 4) {
                log::warn("early tag: could not parse layout '{}'", data);
                return loaded;
            }

            loaded.sizeX = values[0];
            loaded.sizeY = values[1];
            loaded.posX = values[2];
            loaded.posY = values[3];
            log::info("early tag: layout {}", data);
            return loaded;
        }();
        return layout;
    }

    void saveTagLayout() {
        auto const& layout = tagLayout();

        std::ostringstream out;
        out << layout.sizeX << ' ' << layout.sizeY << ' ' << layout.posX << ' ' << layout.posY << '\n';

        auto const dir = Mod::get()->getSaveDir();
        (void)file::createDirectoryAll(dir);
        if (!file::writeString(layoutPath(), out.str())) {
            log::warn("early tag: could not write layout to {}", layoutPath().string());
        }
    }

    void refreshTags() {
        auto* scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return;

        std::vector<CCNode*> cells;
        collectCells(scene, cells);

        for (auto* node : cells) {
            auto* cell = static_cast<LevelCell*>(node);
            if (auto* old = cell->getChildByIDRecursive("jl-early-level-badge")) old->removeFromParent();
            if (!cell->m_level) continue;
            if (!isEarly(static_cast<int>(cell->m_level->m_levelID))) continue;

            buildTag(cell, cell->m_level->m_levelName);
        }
    }
}
