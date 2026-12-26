#include "online.h"
#include "catalog.h"
#include "media.h"
#include "net.h"
#include "services.h"
#include "sonos.h"

#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <ctime>

namespace online {
namespace {
using namespace game;

// The controller's services share HTTP buffers. Give them a single owner;
// the UI only accesses the job data before submit or after completion.
enum class Job { Wifi, Scan, Lists, Tracks, Art, Play, Pause };
TaskHandle_t worker = nullptr;
std::atomic<Remote> result{Remote::Ready};
std::atomic<bool> cancel{false};
Job job;
std::string error;
std::vector<sonos::Zone> rooms;
std::vector<svc::Playlist> lists;
std::vector<svc::Track> tracks;
size_t room = 0, list = 0;
bool more = false, active = false;
int offset = 0;
Config filters;
Action role;
Song song;
Mode mode;
uint16_t* pixels;

bool connectWifi() {
    // For provisioning the caller already supplied the new SSID and password.
    if (job != Job::Wifi) net::requestConnect("", "");
    do {
        net::loop(Serial);
        delay(20);
    } while (net::state() == net::State::Connecting && !cancel);
    if (!net::connected()) {
        error = "Check Wi-Fi. Run groovebolt_wifi.py on Home.";
        return false;
    }
    if (job == Job::Wifi) return true;
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    for (int i = 0; time(nullptr) < 1700000000 && i < 100 && !cancel; ++i) delay(100);
    if (time(nullptr) < 1700000000) {
        error = "Cannot set clock for Spotify. Check internet and NTP.";
        return false;
    }
    return true;
}

bool work() {
    error.clear();
    switch (job) {
        case Job::Wifi: return connectWifi();
        case Job::Scan:
            rooms.clear();
            if (!svc::signedIn()) {
                error = "Sign in with spotify_auth.py on Home first.";
                return false;
            }
            if (!connectWifi() || cancel) return false;
            if (sonos::scanRooms(rooms) && !rooms.empty()) return true;
            error = "No Sonos rooms. Check the network, then rescan.";
            return false;
        case Job::Lists:
            if (!svc::playlists(offset, lists, more, error)) return false;
            if (!lists.empty()) return true;
            error = "No playlists found. Try search.";
            return false;
        case Job::Tracks:
            return svc::tracks(filters.era, filters.genre ? genres[filters.genre] : "",
                               lists.empty() ? "" : lists[list].id, tracks, error);
        case Job::Art: {
            constexpr size_t capacity = 128 * 1024;
            auto* image = static_cast<uint8_t*>(heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM));
            size_t n = 0;
            if (image) svc::image(tracks[song.mediaId - 1], mode == Mode::Artist, image, capacity, n);
            bool ok = !cancel && media::remoteArt(song, mode, pixels, image, n);
            heap_caps_free(image);
            return ok;
        }
        case Job::Play: {
            uint32_t started = millis();
            if (!cancel && svc::startTrack(tracks[song.mediaId - 1], rooms[room].id)) {
                while (!cancel && millis() - started < 22000) {
                    if (sonos::clipPlaying()) return true;
                    delay(180);
                }
            }
            return false;
        }
        case Job::Pause: return sonos::pauseClip();
    }
    return false;
}

void run(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        result.store(work() ? Remote::Ready : Remote::Failed);
    }
}

bool submit(Job task) {
    if (!worker || result == Remote::Pending) return false;
    job = task;
    cancel = false;
    result = Remote::Pending;
    xTaskNotifyGive(worker);
    return true;
}

void request(View& v, Job task, const char* status) {
    v.busy = submit(task);
    v.status = v.busy ? status : "Network worker unavailable. Restart or play offline.";
}

// Consume the same USB commands as the controller, only on Home. Never echo
// credential lines or accept a truncated one.
void command(View& v, char* line) {
    if (!strcmp(line, "X")) {
        svc::clearCredentials("spotify");
        svc::loop(false);
        v.status = "Spotify signed out.";
    } else if (!strncmp(line, "S spotify|", 10)) {
        char* id = line + 10;
        char* token = strchr(id, '|');
        if (!token) return;
        *token++ = 0;
        char* secret = strchr(token, '|');
        if (!secret) return;
        *secret++ = 0;
        if (!*id || !*token || strlen(id) >= 48 || strlen(token) >= 400 || strlen(secret) >= 80) {
            v.status = "Invalid Spotify sign-in. Retry.";
            return;
        }
        svc::storeCredentials("spotify", id, token, secret);
        svc::loop(false);
        v.status = svc::signedIn() ? "Spotify sign-in saved." : "Spotify sign-in failed.";
    } else if (!strncmp(line, "W ", 2)) {
        char* name = line + 2;
        char* pass = strchr(name, '|');
        if (!pass) return;
        *pass++ = 0;
        if (!*name || strlen(name) > 32 || strlen(pass) > 64) return;
        net::requestConnect(name, pass);
        request(v, Job::Wifi, "Connecting to home Wi-Fi...");
    }
}
} // namespace

void begin() {
    WiFi.persistent(false);
    net::begin();
    svc::begin();
    sonos::begin();
    xTaskCreate(run, "music-net", 32768, nullptr, 1, &worker);
}

bool provision(View& v) {
    if (v.busy) {
        if (result == Remote::Pending) return false;
        v.status = result == Remote::Ready ? "Home Wi-Fi saved." : error;
        v.busy = false;
        WiFi.mode(WIFI_OFF);
        return true;
    }
    static char line[560];
    static size_t n = 0;
    while (Serial.available()) {
        int c = Serial.read();
        if (c == '\r') continue;
        if (c == '\n') {
            if (n < sizeof(line)) {
                line[n] = 0;
                command(v, line);
            }
            memset(line, 0, sizeof(line));
            n = 0;
            return true;
        }
        if (n < sizeof(line)) line[n++] = char(c);
    }
    return false;
}

void input(View& v, Action action) {
    if (v.busy) return;
    v.status.clear();
    auto& c = v.config;
    if (action == Action::Spotify || action == Action::Scan) {
        v.scene = Scene::Source;
        v.streaming = true;
        v.room.clear();
        v.playlist.clear();
        room = 0;
        lists.clear();
        request(v, Job::Scan, "Connecting to Wi-Fi and finding Sonos...");
    } else if (action == Action::Room && !rooms.empty()) {
        room = (room + 1) % rooms.size();
        v.room = rooms[room].name;
    } else if (action == Action::Era) {
        c.era = !c.era ? 1960 : c.era >= 2020 ? 0 : c.era + 10;
    } else if (action == Action::Search || action == Action::Genre) {
        lists.clear();
        v.playlist.clear();
        c.genre = action == Action::Genre ? (c.genre + 1) % (genreCount - 1) : 0;
    } else if (action == Action::Playlist && !v.room.empty()) {
        c.genre = 0;
        if (!lists.empty() && list + 1 < lists.size()) v.playlist = lists[++list].name;
        else {
            offset = !lists.empty() && more ? offset + 10 : 0;
            list = 0;
            request(v, Job::Lists, "Reading Spotify playlists...");
        }
    } else if ((action == Action::Solo || action == Action::Host) && !v.room.empty()) {
        filters = c;
        role = action;
        request(v, Job::Tracks, "Finding songs on Spotify...");
    }
}

Action poll(View& v, std::vector<Song>& songs) {
    if (!v.busy || result == Remote::Pending) return Action::None;
    v.busy = false;
    v.status = error;
    if (job == Job::Lists) {
        if (result == Remote::Failed) lists.clear();
        v.playlist = lists.empty() ? "" : lists[list].name;
    } else if (result == Remote::Ready) {
        if (job == Job::Scan) v.room = rooms[room].name;
        if (job == Job::Tracks) {
            songs.clear();
            for (const auto& t : tracks)
                songs.push_back({t.title, t.artist, t.album, t.year, filters.genre, int(songs.size()) + 1});
            return role;
        }
    }
    return Action::None;
}

bool prepare(const Song& s, Mode m, uint16_t* art) {
    if (result == Remote::Pending || s.mediaId <= 0 || size_t(s.mediaId) > tracks.size()) return false;
    song = s;
    mode = m;
    pixels = art;
    return submit(Job::Art);
}

bool sound(bool play) {
    if (play) {
        active = submit(Job::Play);
        return active;
    }
    if (result == Remote::Pending) {
        cancel = true;
        return false;
    }
    if (!active) return true;
    active = false;
    return submit(Job::Pause);
}

Remote progress() { return result; }

bool close() {
    // A SOAP call can finish after a disconnect. Serialize cleanup behind it
    // before freeing the catalog, reusing the art buffer or dropping Wi-Fi.
    sound(false);
    if (result == Remote::Pending || active) return false;
    tracks.clear();
    lists.clear();
    rooms.clear();
    return true;
}
} // namespace online
