#pragma once

#include <Geode/Geode.hpp>

// Keeps the official JustLand main levels up to date.
// The server publishes an index code (indexCode.txt) and a package <code>.zip next to it.
namespace LevelSync {
    // true once a levels package has been installed (its index is cached)
    bool packageInstalled();

    // forgets the cached index so the next launch downloads the package again
    void clearIndex();

    // called on the main menu: compares the server index with the cached one and
    // downloads or updates the package when needed (not used in dev mode)
    void startSync();
}
