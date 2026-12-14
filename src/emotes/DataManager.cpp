#include "DataManager.hpp"

using namespace CustomEmotes::Impl;
using namespace geode::prelude;

int DataManager::GetNextEmoteContainerBase() {
    const auto base = this->m_currentEmoteBase;
    this->m_currentEmoteBase += kBaseStep;
    return base;
}

void DataManager::RegisterContainer(std::unique_ptr<CustomEmotesContainer>&& container) {
    this->m_openContainers.push_back(std::move(container));
}

CustomEmotes::CustomEmoteDef* DataManager::DefBySpriteTag(const int tag) const {
    if (tag < kStartingBase) return nullptr;

    const int slot = (tag - kStartingBase) / kBaseStep;
    if (slot >= this->m_openContainers.size()) return nullptr;

    const auto result = this->m_openContainers[slot]->DefByAbsoluteIndex(tag);
    return result.unwrapOr(nullptr);
}