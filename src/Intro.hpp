#pragma once

// First-run intro: after the official levels are ready, a faded scene with the intro background
// and a dialogue, then a fade back to the main menu. Shown once per install.
namespace Intro {
    // starts the intro if it was not shown yet (called once the levels are ready)
    void startIfNeeded();

    // makes the intro play again on the next launch (dev settings)
    void resetSeen();
}
