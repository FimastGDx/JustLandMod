#include <array>
#include <Geode/Geode.hpp>

#include "CustomEmotes.hpp"
#include "IntroAssets.hpp"

using namespace geode::prelude;

namespace {
    struct EmbeddedEmote final {
        const unsigned char* data;
        std::size_t size;
        std::string_view name;
        float scale;
    };
}

$on_game(Loaded) {
    // The game can load more than once per process; register the emotes only once.
    static bool registered = false;
    if (registered) return;
    registered = true;

    auto result = CustomEmotes::CustomEmotesContainer::create("JustLand");
    if (!result.ok()) {
        log::warn("Could not create the JustLand emote container. Emotes will not be available.");
        return;
    }

    auto* container = result.unwrap();

    // :kafif: is added first so it shows up before the soggy emotes in the picker.
    const std::array<EmbeddedEmote, 8> emotes {{
        {EMOTE_KAFIF_PNG, sizeof(EMOTE_KAFIF_PNG), "kafif", 128.0f / 96.0f},
        {EMOTE_SOGGY_ORIGINAL_PNG, sizeof(EMOTE_SOGGY_ORIGINAL_PNG), "soggy", 1.0f},
        {EMOTE_SOGGY_CUP_PNG, sizeof(EMOTE_SOGGY_CUP_PNG), "soggy_cup", 1.0f},
        {EMOTE_SOGGY_DRY_PNG, sizeof(EMOTE_SOGGY_DRY_PNG), "soggy_dry", 1.0f},
        {EMOTE_SOGGY_FEAR_PNG, sizeof(EMOTE_SOGGY_FEAR_PNG), "soggy_fear", 1.0f},
        {EMOTE_SOGGY_SNIFF_PNG, sizeof(EMOTE_SOGGY_SNIFF_PNG), "soggy_sniff", 1.0f},
        {EMOTE_SOGGY_WHAT_PNG, sizeof(EMOTE_SOGGY_WHAT_PNG), "soggy_what", 1.0f},
        {EMOTE_SOG_HEART_PNG, sizeof(EMOTE_SOG_HEART_PNG), "soggy_heart", 1.0f},
    }};

    for (const auto& emote : emotes) {
        CustomEmotes::CustomEmoteOptions options {};
        options.scale = emote.scale;

        const auto res = container->NewEmoteFromEmbeddedImage(emote.data, emote.size, std::string(emote.name), options);
        if (!res.ok())
            log::warn("Emote '{}' could not be created - {}", emote.name, res.unwrapErr());
        else
            log::info("created emote '{}'", emote.name);
    }
}
