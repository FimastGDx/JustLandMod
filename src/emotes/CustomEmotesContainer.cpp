#define GEODE_DEFINE_EVENT_EXPORTS
#include "CustomEmotes.hpp"
#include "DataManager.hpp"
#include <algorithm>
#include <ranges>

#include "EmojiRegistryManager.hpp"

using namespace geode::prelude;
using namespace CustomEmotes::Impl;
using namespace CustomEmotes;

Result<CustomEmotesContainer*> CustomEmotesContainer::create(const std::string& name) {
    auto* dataManager = DataManager::GetSingleton();
    const int containerBase = dataManager->GetNextEmoteContainerBase();

    auto container = std::make_unique<CustomEmotesContainer>();
    container->m_name = name;
    container->m_particleBase = containerBase;

    auto* raw = container.get();
    dataManager->RegisterContainer(std::move(container));
    return Ok(raw);
}

Result<CustomEmoteDef*> CustomEmotesContainer::DefByRelativeIndex(const int index) const {
    if (index < 0 || index >= this->m_emotes.size())
        return Err("Index out of range");

    auto* defPtr = this->m_emotes[index].get();
    return Ok(defPtr);
}

Result<CustomEmoteDef*> CustomEmotesContainer::DefByAbsoluteIndex(const int index) const {
    const int relativeIndex = index - this->m_particleBase;
    return this->DefByRelativeIndex(relativeIndex);
}


Result<CustomEmoteDef*> CustomEmotesContainer::DefByName(const std::string& rawName) const {
    const auto name = geode::utils::string::toLower(rawName);

    //search standalones
    if (this->m_emoteNameLookupMap.contains(name))
        return Ok(this->m_emoteNameLookupMap.at(name));

    //now search aliases
    if (this->m_emoteAliases.contains(name))
        return Ok(this->m_emoteAliases.at(name).get());

    return Err("No CustomEmoteDef with name '{}' found in container", name);
}

bool CustomEmotesContainer::IsFull() const {
    return this->m_emotes.size() == kBaseStep;
}

int CustomEmotesContainer::GetParticleIndexBase() const {
    return this->m_particleBase;
}

const std::string_view CustomEmotesContainer::GetName() const {
    return this->m_name;
}

void CustomEmotesContainer::SetName(const std::string& newName) {
    this->m_name = newName;
}


Result<CustomEmoteDef*> CustomEmotesContainer::AddAliasForEmote(CustomEmoteDef* emote, const std::string& aliasName) {
    if (emote->IsAlias())
        return Err("cannot call CustomEmotesContainer::AddAliasForEmote with an emote alias");
    if (emote->m_owningContainer != this)
        return Err("Cannot create an alias for an emote that does not belong to this container ('{}')", aliasName);

    const auto loweredName = geode::utils::string::toLower(aliasName);
    if (this->m_emoteAliases.contains(loweredName) || this->m_emoteNameLookupMap.contains(loweredName))
        return Err("An alias under the name '{}' already exists in this container", aliasName);


    const auto alias = std::make_shared<CustomEmoteDef>(*emote);
    alias->m_name = loweredName;
    alias->m_canonicalDef = emote;
    alias->m_def.m_isAlias = true;
    alias->m_def.m_name = alias->m_name.c_str();

    this->m_emoteAliases.emplace(alias->m_name.c_str(), alias);
    return Ok(alias.get());
}

const std::vector<CustomEmoteDef*> CustomEmotesContainer::GetAllCustomEmoteDefs() const {
    std::vector<CustomEmoteDef*> out {};
    out.reserve(this->m_emotes.size());

    std::ranges::transform(this->m_emotes, std::back_inserter(out), [](const auto& ptr) -> CustomEmoteDef* {
        return ptr.get();
    });

    return out;
}

std::vector<CustomEmoteDef*> CustomEmotesContainer::GetAllCustomEmoteAliases() const {
    std::vector<CustomEmoteDef*> out {};

    //okay this views stuff is actually insanely cool
    auto rawPtrs = this->m_emoteAliases | std::views::values | std::views::transform([](const auto& ptr) -> CustomEmoteDef* {
        return ptr.get();
    });

    out.assign(rawPtrs.begin(), rawPtrs.end());
    return out;
}

bool CustomEmotesContainer::IsEnabled() const {
    return this->m_enabled;
}

void CustomEmotesContainer::SetEnabled(const bool newEnabled) {
    this->m_enabled = newEnabled;
}

Result<std::vector<CustomEmoteDef*>> CustomEmotesContainer::GetAllAliasesForEmote(const CustomEmoteDef* emote) const {
    if (emote->IsAlias())
        return Err("cannot call CustomEmotesContainer::GetAllAliasesForEmote with an emote alias");
    if (emote->m_owningContainer != this)
        return Err("cannot call CustomEmotesContainer::GetAllAliasesForEmote with an emote that does not belong to this container");

    std::vector<CustomEmoteDef*> out {};

    for (const auto& alias: this->m_emoteAliases | std::views::values) {
        if (alias->m_relativeParticleIndex == emote->m_relativeParticleIndex)
            out.push_back(alias.get());
    }

    return Ok(out);
}


//create an EmoteDef for the given CustomEmote data.
static EmoteDef makeEmoteDefForCustom(const std::string_view name, const int absoluteIndex, const CustomEmoteOptions& options) {
    return EmoteDef {
        .m_name = name.data(),
        .m_particleIndex = static_cast<unsigned int>(absoluteIndex), //TODO: FIX once changed in bindings
        .m_scale = options.scale,
        .m_x = options.x, .m_y = options.y,
        .m_color = options.color,
        .m_isAlias = false,
        .m_flipX = options.flipX
    };
}

Result<CustomEmoteDef*> CustomEmotesContainer::NewEmoteFromImage(const std::string_view fileName, const std::string& rawEmoteName, const CustomEmoteOptions& options) {
    if (this->IsFull())
        return Err("This container is full. Please use another one.");

    //must lower it to match vanilla.
    auto emoteName = geode::utils::string::toLower(rawEmoteName);
    if (this->m_emoteNameLookupMap.contains(emoteName) || this->m_emoteAliases.contains(emoteName))
        return Err("An emote/alias under the name '{}' already exists in this container.", emoteName);



    //add image to cache
    auto* textureCache = CCTextureCache::sharedTextureCache();
    auto* spriteFrameCache = CCSpriteFrameCache::sharedSpriteFrameCache();

    auto* texture = textureCache->addImage(fileName.data(), false);
    if (!texture)
        return Err("Image '{}' couldn't be added to the texture cache", fileName);

    //bounds check + name setup
    const auto size = texture->getContentSize();
    const auto absoluteIndex = this->m_particleBase + this->m_nextRelativeIndex;
    auto targetName = fmt::format("particle_{}_001.png", absoluteIndex);

    if (size.width <= 0 || size.height <= 0)
        return Err("Image '{}' has invalid dimensions", fileName);

    //and frame to cache
    auto* frame = CCSpriteFrame::createWithTexture(texture, {0, 0, size.width, size.height});
    spriteFrameCache->addSpriteFrame(frame, targetName.c_str());



    //construct custom emote def.
    const auto customDef = std::make_shared<CustomEmoteDef>();
    customDef->m_name = emoteName;

    const auto def = makeEmoteDefForCustom(customDef->m_name, absoluteIndex, options); //the string_view::data() dangles otherwise.
    customDef->m_canonicalDef = customDef.get();
    customDef->m_def = def;
    customDef->m_relativeParticleIndex = this->m_nextRelativeIndex++;
    customDef->m_owningContainer = this;
    customDef->m_enabled = true;

    this->m_emoteNameLookupMap.emplace(customDef->m_name, customDef.get());
    this->m_emotes.push_back(customDef);

    const auto registerRes = EmoteRegistryManager::GetSingleton()->RegisterEmoji(std::move(emoteName), std::move(targetName));
    if (!registerRes) log::warn("could not add custom emote to geode::Label: {}", registerRes.unwrapErr());

    return Ok(customDef.get());
}



Result<CustomEmoteDef*> CustomEmotesContainer::NewEmoteFromEmbeddedImage(const unsigned char* data, const std::size_t dataSize, const std::string& rawEmoteName, const CustomEmoteOptions& options) {
    if (this->IsFull())
        return Err("This container is full. Please use another one.");

    //must lower it to match vanilla.
    auto emoteName = geode::utils::string::toLower(rawEmoteName);
    if (this->m_emoteNameLookupMap.contains(emoteName) || this->m_emoteAliases.contains(emoteName))
        return Err("An emote/alias under the name '{}' already exists in this container.", emoteName);



    //decode the embedded image bytes into a texture.
    auto* image = new CCImage();
    if (!image->initWithImageData(const_cast<unsigned char*>(data), static_cast<unsigned long>(dataSize))) {
        image->release();
        return Err("Embedded image for emote '{}' could not be decoded", emoteName);
    }

    auto* texture = new CCTexture2D();
    const bool textureInitRes = texture->initWithImage(image);
    image->release();
    if (!textureInitRes) {
        texture->release();
        return Err("Embedded image for emote '{}' could not be turned into a texture", emoteName);
    }

    //bounds check + name setup
    const auto size = texture->getContentSize();
    const auto absoluteIndex = this->m_particleBase + this->m_nextRelativeIndex;
    auto targetName = fmt::format("particle_{}_001.png", absoluteIndex);

    if (size.width <= 0 || size.height <= 0) {
        texture->release();
        return Err("Embedded image for emote '{}' has invalid dimensions", emoteName);
    }

    //and frame to cache
    auto* frame = CCSpriteFrame::createWithTexture(texture, {0, 0, size.width, size.height});
    if (!frame) {
        texture->release();
        return Err("Could not create a sprite frame for emote '{}'", emoteName);
    }
    //the frame cache retains the frame, which in turn retains the texture.
    CCSpriteFrameCache::sharedSpriteFrameCache()->addSpriteFrame(frame, targetName.c_str());
    texture->release();



    //construct custom emote def.
    const auto customDef = std::make_shared<CustomEmoteDef>();
    customDef->m_name = emoteName;

    const auto def = makeEmoteDefForCustom(customDef->m_name, absoluteIndex, options); //the string_view::data() dangles otherwise.
    customDef->m_canonicalDef = customDef.get();
    customDef->m_def = def;
    customDef->m_relativeParticleIndex = this->m_nextRelativeIndex++;
    customDef->m_owningContainer = this;
    customDef->m_enabled = true;

    this->m_emoteNameLookupMap.emplace(customDef->m_name, customDef.get());
    this->m_emotes.push_back(customDef);

    const auto registerRes = EmoteRegistryManager::GetSingleton()->RegisterEmoji(std::move(emoteName), std::move(targetName));
    if (!registerRes) log::warn("could not add custom emote to geode::Label: {}", registerRes.unwrapErr());

    return Ok(customDef.get());
}



Result<CustomEmoteDef*> CustomEmotesContainer::NewEmoteFromSpritesheet(const std::string_view frameName, const std::string& rawEmoteName, const CustomEmoteOptions& options) {
    if (this->IsFull())
        return Err("This container is full. Please use another one.");

    //must lower it to match vanilla.
    auto emoteName = geode::utils::string::toLower(rawEmoteName);
    if (this->m_emoteNameLookupMap.contains(emoteName) || this->m_emoteAliases.contains(emoteName))
        return Err("An emote/alias under the name '{}' already exists in this container.", emoteName);



    //check if it exists under the format name and add it if it doesnt
    auto* spriteFrameCache = CCSpriteFrameCache::sharedSpriteFrameCache();
    auto* frame = spriteFrameCache->spriteFrameByName(frameName.data()); //geode fallback textures, no check :3

    const auto absoluteIndex = this->m_particleBase + this->m_nextRelativeIndex;
    auto targetName = fmt::format("particle_{}_001.png", absoluteIndex);
    spriteFrameCache->addSpriteFrame(frame, targetName.c_str());




    //construct custom emote def.
    const auto customDef = std::make_shared<CustomEmoteDef>();
    customDef->m_name = emoteName;

    const auto def = makeEmoteDefForCustom(customDef->m_name, absoluteIndex, options);
    customDef->m_canonicalDef = customDef.get();
    customDef->m_def = def;
    customDef->m_relativeParticleIndex = this->m_nextRelativeIndex++;
    customDef->m_owningContainer = this;
    customDef->m_enabled = true;

    this->m_emoteNameLookupMap.emplace(customDef->m_name, customDef.get());
    this->m_emotes.push_back(customDef);

    const auto registerRes = EmoteRegistryManager::GetSingleton()->RegisterEmoji(std::move(emoteName), std::move(targetName));
    if (!registerRes) log::warn("could not add custom emote to geode::Label: {}", registerRes.unwrapErr());

    return Ok(customDef.get());
}