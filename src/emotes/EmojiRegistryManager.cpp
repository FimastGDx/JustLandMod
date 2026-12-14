#include "EmojiRegistryManager.hpp"

using namespace CustomEmotes::Impl;
using namespace geode::prelude;

//note: strings are pre-lowered by callers. thanks :3
Result<> EmoteRegistryManager::RegisterEmoji(std::string name, std::string frameName) {
    if (this->m_registeredEmojis.contains(name))
        return Err("emote already exists");


    //utf8 -> utf32
    auto convertRes = geode::utils::string::utf8ToUtf32(name);
    if (convertRes.isErr()) return Err("could not convert emote name to utf32: {}", convertRes.unwrapErr());

    auto key = std::move(convertRes.unwrap());
    key.insert(key.begin(), U':');
    key.push_back(U':');

    EmoteEntry entry {
        .registryKey = std::move(key),
        .frameName = std::move(frameName)
    };

    auto [it, _] = this->m_registeredEmojis.emplace(std::move(name), std::move(entry));

    //add to label's registry
    auto& registry = const_cast<geode::EmojiRegistry&>(geode::EmojiRegistry::vanillaEmojis());
    registry.insert(it->second.registryKey, it->second.frameName);

    return Ok();
}