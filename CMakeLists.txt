cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
else()
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()

project(MLE VERSION 9.0.0 LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp) # hi
message(${SOURCES})
add_library(${PROJECT_NAME} SHARED ${SOURCES})
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

setup_geode_mod(${PROJECT_NAME})

CPMAddPackage(
    NAME simpleini
    GITHUB_REPOSITORY brofield/simpleini
    GIT_TAG origin/master
)
include_directories(${simpleini_SOURCE_DIR})

# Intro assets are compiled into the binary as byte arrays (mod resources are not packed into the .geode here).
# assets/<file>:<C array name>
set(INTRO_ASSETS
    "central-bg.png:INTRO_BG_PNG"
    "justland.png:INTRO_ICON_PNG"
    "vignette.png:INTRO_VIGNETTE_PNG"
    "introLog.json:INTRO_LOG_JSON"
    "introMusic.ogg:INTRO_MUSIC_OGG"
    "creditsBtn.png:CREDITS_BTN_PNG"
    "glorius.png:CREDITS_GLORIUS_PNG"
    "fimastgd.png:CREDITS_FIMASTGD_PNG"
    "decoloca.png:CREDITS_DECOLOCA_PNG"
    "playBtn.png:NEWS_PLAY_PNG"
    "newsArrow.png:NEWS_ARROW_PNG"
    "kafif.png:EMOTE_KAFIF_PNG"
    "soggy_original.png:EMOTE_SOGGY_ORIGINAL_PNG"
    "soggy_cup.png:EMOTE_SOGGY_CUP_PNG"
    "soggy_dry.png:EMOTE_SOGGY_DRY_PNG"
    "soggy_fear.png:EMOTE_SOGGY_FEAR_PNG"
    "soggy_sniff.png:EMOTE_SOGGY_SNIFF_PNG"
    "soggy_what.png:EMOTE_SOGGY_WHAT_PNG"
    "sog_heart.png:EMOTE_SOG_HEART_PNG"
    "moderatorBadge_01.png:BADGE_MODERATOR_PNG"
    "elderModeratorBadge_02.png:BADGE_ELDER_MODERATOR_PNG"
    "leaderboardModBadge_03.png:BADGE_LEADERBOARD_MOD_PNG"
    "ownerBadge_04.png:BADGE_OWNER_PNG"
    "devBadge_05.png:BADGE_DEV_PNG"
    "ytBadge_06.png:BADGE_YT_PNG"
    "verifiedBadge_07.png:BADGE_VERIFIED_PNG"
    "levelRushBadge_08.png:BADGE_LEVEL_RUSH_PNG"
    "creatorBadge_09.png:BADGE_CREATOR_PNG"
    "earlyAccessBadge_10.png:BADGE_EARLY_ACCESS_PNG"
    "supporterBadge_11.png:BADGE_SUPPORTER_PNG"
    "earlyPill.png:EARLY_PILL_PNG"
)
set(INTRO_HEADER_CONTENT "#pragma once\n")
foreach(asset IN LISTS INTRO_ASSETS)
    string(REPLACE ":" ";" asset_parts "${asset}")
    list(GET asset_parts 0 asset_file)
    list(GET asset_parts 1 asset_var)
    set(asset_path "${CMAKE_CURRENT_SOURCE_DIR}/assets/${asset_file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${asset_path}")
    file(READ "${asset_path}" asset_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," asset_bytes "${asset_hex}")
    string(APPEND INTRO_HEADER_CONTENT "inline constexpr unsigned char ${asset_var}[] = {${asset_bytes}};\n")
endforeach()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/IntroAssets.hpp" "${INTRO_HEADER_CONTENT}")
target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
