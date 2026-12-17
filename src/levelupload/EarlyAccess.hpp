#pragma once

#include <Geode/Geode.hpp>

#include <functional>
#include <string>

namespace JLEarly {
    enum class RoleCheck {
        Granted,
        Denied,
        Failed,
    };

    // Levels the GDPS reports as still inside their 24 hour early window. The
    // server sends the unix time the window ends, so a stale list entry also
    // loses its badge once the window is over.
    void markEarly(int levelID, long long expiresAt);
    bool isEarly(int levelID);

    // Called with the raw response of a level list request; picks up the
    // "jlEarly:<unixExpiry>:" segment the GDPS appends to early levels.
    void scanLevelList(std::string const& response);

    // Whether the player may publish a level early is decided by the roles the
    // GDPS returns for the account ("Owner:Early Access:Player").
    void requestRoleCheck(std::string const& username, std::function<void(RoleCheck)> callback);

    // Set when the player picks "Upload Early"; the request hook consumes it and
    // adds the early flag to the level upload request.
    void setPendingEarlyUpload(bool pending);
    bool consumePendingEarlyUpload();
}
