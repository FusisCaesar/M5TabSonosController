#pragma once

#include "catalog.h"

#include <ArduinoJson.h>
#include <cstring>
#include <utility>

namespace svc {
namespace catalog {

constexpr int pageSize = 10;
constexpr size_t maxTracks = 30;
constexpr int latestYear = 2026;

inline std::string searchQuery(int era, const std::string& genre) {
    int end = era && era < latestYear - 9 ? era + 9 : latestYear;
    std::string q = "year:" + std::to_string(era ? era : 1960) + "-" + std::to_string(end);
    if (!genre.empty()) q += " genre:" + (genre.find(' ') == std::string::npos ? genre : "\"" + genre + "\"");
    return q;
}

inline bool validId(const std::string& id) {
    return !id.empty() && id.size() < 48 &&
           id.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") == std::string::npos;
}

// Spotify supplies UTF-8; don't leave a partial code point in a game packet.
inline std::string label(const char* text, bool title = false) {
    size_t n = strlen(text);
    if (n > 28) {
        // A clipped final word must not become a keyboard answer.
        n = title ? 25 : 28;
        while (n && (text[n] & 0xc0) == 0x80) --n;
        if (title) return std::string(text, n) + "...";
    }
    return std::string(text, n);
}

inline int releaseYear(const char* date) {
    size_t n = strlen(date);
    if (n != 4 && n != 7 && n != 10) return 0;
    for (size_t i = 0; i < n; ++i) {
        if (i == 4 || i == 7) {
            if (date[i] != '-') return 0;
        } else if (date[i] < '0' || date[i] > '9') return 0;
    }
    int year = 0;
    for (int i = 0; i < 4; ++i) year = year * 10 + date[i] - '0';
    return year >= 1000 && year <= latestYear ? year : 0;
}

inline std::string artwork(JsonArrayConst images) {
    const char* best = "";
    int distance = 100000;
    for (JsonObjectConst im : images) {
        const char* url = im["url"] | "";
        if (strncmp(url, "https://", 8)) continue;
        int width = im["width"] | 0;
        int diff = width > 300 ? width - 300 : width > 0 ? 300 - width : 99999;
        if (diff < distance) {
            best = url;
            distance = diff;
        }
    }
    return best;
}

inline bool playlistPage(const char* json, std::vector<Playlist>& out, bool& more) {
    JsonDocument filter, doc;
    filter["items"][0]["id"] = true;
    filter["items"][0]["name"] = true;
    filter["next"] = true;
    if (deserializeJson(doc, json, DeserializationOption::Filter(filter)) || !doc["items"].is<JsonArray>())
        return false;
    more = !doc["next"].isNull();
    for (JsonObjectConst row : doc["items"].as<JsonArrayConst>()) {
        Playlist p{row["id"] | "", row["name"] | ""};
        if (validId(p.id) && !p.name.empty()) out.push_back(std::move(p));
        if (out.size() >= pageSize) break;
    }
    return true;
}

inline void trackFilter(JsonObject obj) {
    for (const char* key : {"id", "name", "type", "duration_ms", "is_local", "is_playable"})
        obj[key] = true;
    obj["restrictions"]["reason"] = true;
    obj["available_markets"] = true;
    obj["artists"][0]["name"] = true;
    obj["artists"][0]["id"] = true;
    obj["album"]["name"] = true;
    obj["album"]["release_date"] = true;
    obj["album"]["images"][0]["url"] = true;
    obj["album"]["images"][0]["width"] = true;
}

inline bool trackPage(const char* json, bool playlist, int era, std::vector<Track>& out, bool& more) {
    JsonDocument filter, doc;
    JsonObject page = playlist ? filter.to<JsonObject>() : filter["tracks"].to<JsonObject>();
    page["next"] = true;
    JsonObject row = page["items"][0].to<JsonObject>();
    if (playlist) {
        row["is_local"] = true;
        trackFilter(row["item"].to<JsonObject>());
        trackFilter(row["track"].to<JsonObject>());
    } else trackFilter(row);
    if (deserializeJson(doc, json, DeserializationOption::Filter(filter))) return false;
    JsonObjectConst data = playlist ? doc.as<JsonObjectConst>() : doc["tracks"].as<JsonObjectConst>();
    if (!data["items"].is<JsonArrayConst>()) return false;
    more = !data["next"].isNull();
    for (JsonObjectConst entry : data["items"].as<JsonArrayConst>()) {
        if (out.size() >= maxTracks) break;
        if (entry["is_local"] | false) continue;
        JsonObjectConst t = entry;
        if (playlist) {
            t = entry["item"].as<JsonObjectConst>();
            if (t.isNull()) t = entry["track"].as<JsonObjectConst>();
        }
        if (t.isNull() || strcmp(t["type"] | "track", "track") || (t["is_local"] | false) ||
            !(t["is_playable"] | true) || !t["restrictions"]["reason"].isNull() ||
            (t["available_markets"].is<JsonArrayConst>() && !t["available_markets"].size()) ||
            (t["duration_ms"] | 40000) < 40000) continue;
        Track song;
        song.year = releaseYear(t["album"]["release_date"] | "");
        if (!song.year || (!playlist && !era && song.year < 1960) || (era && song.year / 10 * 10 != era)) continue;
        song.id = t["id"] | "";
        if (!validId(song.id)) continue;
        bool duplicate = false;
        for (const auto& prev : out) if (prev.id == song.id) duplicate = true;
        if (duplicate) continue;
        song.title = label(t["name"] | "", true);
        song.artist = label(t["artists"][0]["name"] | "");
        song.album = label(t["album"]["name"] | "");
        if (song.title.empty() || song.artist.empty() || song.album.empty()) continue;
        song.artistId = t["artists"][0]["id"] | "";
        song.cover = artwork(t["album"]["images"].as<JsonArrayConst>());
        out.push_back(std::move(song));
    }
    return true;
}

} // namespace catalog
} // namespace svc
