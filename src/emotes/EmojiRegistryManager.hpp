#pragma once

#include <Geode/Geode.hpp>
#include "CustomEmotes.hpp"

namespace CustomEmotes::Impl {
    struct EmoteEntry {
        std::u32string registryKey;
        std::string frameName;
    };

    class EmoteRegistryManager final {
        private:
            std::unordered_map<std::string, EmoteEntry> m_registeredEmojis;

        public:

            geode::Result<> RegisterEmoji(std::string name, std::string frameName);

            static EmoteRegistryManager* GetSingleton() {
                static EmoteRegistryManager singleton;
                return &singleton;
            }
    };
}