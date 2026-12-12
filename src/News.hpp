#pragma once

#include <string>

// The GDPS news feed, rendered by the game's own News popup.
//
// The mod downloads the feed from the JustLand server and fills the news
// fields of MusicDownloadManager, so the original NewsPopup (opened by
// MenuLayer::onNews) shows the GDPS posts with the game's own layout: page
// arrows, page counter, gold title, chat-font text with color tags, images
// and YouTube video previews. RobTop's own feed is disabled.
namespace News {
    // Called when the main menu loads: restores the read marker and the last
    // cached feed, then refreshes the feed from the server.
    void refresh();

    // Called right after the game's News popup opened: remembers that the
    // newest post has been read, so the unread badge stays off.
    void onOpened();

    // Hooks used by the MusicDownloadManager modify at the bottom of News.cpp.
    // Replaces tryUpdateNewsFeed: the feed is downloaded by the mod, not RobTop.
    void onTryUpdateNewsFeed();

    // Replaces downloadNewsImage: images are downloaded from the feed's URLs.
    void onDownloadNewsImage(std::string const& imageKey);
}
