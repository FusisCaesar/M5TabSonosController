#pragma once

#include <stdint.h>
#include <string.h>
#include <strings.h>

namespace sonos {
namespace clip_identity {

// Sonos queue positions are one-based UPnP ui4 values. Never guess track 1
// or accept a numeric prefix when an add or position response is malformed.
inline uint32_t queueNumber(const char* text) {
    if (!text) return 0;
    uint32_t n = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return 0;
        const unsigned digit = *text - '0';
        if (n > (UINT32_MAX - digit) / 10) return 0;
        n = n * 10 + digit;
    }
    return n;
}

inline const char* afterColon(const char* p) {
    if (*p == ':') return p + 1;
    if (!strncasecmp(p, "%3a", 3)) return p + 3;
    if (!strncasecmp(p, "%253a", 5)) return p + 5;
    return nullptr;
}

// Match only the track address, never a reference in metadata or a query.
// The URI syntax is case insensitive but the Spotify base62 ID is not.
inline bool spotifyTrack(const char* uri, const char* id) {
    if (!uri || !id || strlen(id) != 22) return false;
    for (const char* p = id; *p; ++p) {
        if (!(*p >= '0' && *p <= '9') && !(*p >= 'A' && *p <= 'Z') && !(*p >= 'a' && *p <= 'z'))
            return false;
    }
    if (!strncasecmp(uri, "x-sonos-spotify:", 16)) uri += 16;
    else if (!strncasecmp(uri, "x-sonos-http:", 13)) uri += 13;
    if (strncasecmp(uri, "spotify", 7)) return false;
    const char* kind = afterColon(uri + 7);
    if (!kind || strncasecmp(kind, "track", 5)) return false;
    const char* key = afterColon(kind + 5);
    if (!key || strncmp(key, id, 22)) return false;
    const char* end = key + 22;
    return !*end || *end == '?';
}

inline bool matches(uint32_t queued, const char* id, const char* track, const char* trackUri) {
    return queued && queued == queueNumber(track) && spotifyTrack(trackUri, id);
}

}  // namespace clip_identity
}  // namespace sonos
