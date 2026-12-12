#pragma once

namespace News {
    // Replaces the game's news popup: opens the JustLand news page fed by the GDPS server.
    void open();

    // Fetches the feed again so the menu can show the unread badge, like the
    // game refreshes its own news feed when the main menu loads.
    void refresh();

    // True while the newest feed item is newer than the last one the player opened.
    bool hasUnreadNews();
}
