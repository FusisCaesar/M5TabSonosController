#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

// Blocking adapters for a single network worker. No account material travels
// with catalog entries or images. The Sonos household plays the original stream.
namespace svc {
struct Playlist {
    std::string id, name;
};
struct Track {
    std::string id, title, artist, album, artistId, cover;
    int year = 0;
};

bool signedIn();
bool playlists(int offset, std::vector<Playlist>& items, bool& more, std::string& error);
bool tracks(int era, const std::string& genre, const std::string& playlistId,
            std::vector<Track>& items, std::string& error);
bool image(const Track& track, bool portrait, uint8_t* buffer, size_t capacity, size_t& size);
bool startTrack(const Track& track, const std::string& roomId);
} // namespace svc

namespace sonos {
struct Zone {
    std::string id, name;
};
bool scanRooms(std::vector<Zone>& rooms);
bool startClip(const char* roomId, const char* trackId, const char* uri, const char* meta,
               const char* fallbackUri, const char* fallbackMeta);
bool clipPlaying();
bool pauseClip();
} // namespace sonos
