#include "media.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <SD_MMC.h>
#include <ctype.h>
#include <esp_heap_caps.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <utility>

namespace media {
namespace {

constexpr unsigned rate = 22050;
constexpr uint8_t channel = 0;
bool speakerReady = false;
bool mounted = false;
int16_t* pcm = nullptr;
size_t samples = 0;
unsigned repeats = 1;
bool armed = false; // prepared, not yet handed to the speaker

void demoLibrary(std::vector<game::Song>& songs) {
    // Four per decade so a single era filter still leaves a full deck.
    songs = {
        {"Chase the Dawn", "Ivy Lark", "Honey Radio", 1961, 3, -1},
        {"Paper Moon", "Leon Finch", "Blue Avenue", 1963, 2, -2},
        {"Cherry Twist", "Ruby Pike", "Salt Air", 1966, 1, -3},
        {"Bell Street", "Otis Glen", "City Lights", 1969, 5, -4},
        {"Slow River", "June Sable", "Velvet Dusk", 1970, 3, -5},
        {"Wild Honey", "Kit Copper", "Lucky Penny", 1972, 1, -6},
        {"Golden Days", "Pearl May", "Sunday Best", 1975, 2, -7},
        {"Signal Path", "Vera Coil", "Quiet Wire", 1978, 4, -8},
        {"Into Orbit", "Axel Neon", "Night Shift", 1981, 4, -9},
        {"Cold Fire", "Gus Flint", "Iron Sky", 1983, 1, -10},
        {"Mirror Dance", "Belle Iris", "Pink Motel", 1985, 2, -11},
        {"Silver Rain", "Faye Bloom", "After Hours", 1988, 3, -12},
        {"Open Road", "Cleo Crest", "Desert Mile", 1990, 5, -13},
        {"Static Bloom", "Ezra Ash", "Hard Candy", 1993, 1, -14},
        {"Color Rush", "Tess Pine", "Summer Camp", 1996, 2, -15},
        {"Deep Space", "Noel Arc", "Laser Field", 1999, 4, -16},
        {"Final Train", "Luca Vale", "Vinyl Heart", 2001, 3, -17},
        {"Sweet Escape", "Mona Blue", "Rose Glass", 2004, 2, -18},
        {"Cedar Grove", "Beau Elm", "Cabin Days", 2006, 5, -19},
        {"Fast Lane", "Quinn Kite", "Open Circuit", 2009, 4, -20},
        {"Midnight Sun", "Rex Moss", "Black Sand", 2011, 1, -21},
        {"Violet Haze", "Dot Sage", "Warm Echo", 2014, 3, -22},
        {"Ocean Drive", "Milo Frost", "Crystal Bay", 2016, 4, -23},
        {"Satin Waves", "Zoe Dove", "Soft Focus", 2019, 2, -24},
        {"Northern Wind", "Jade Fern", "Red Valley", 2020, 5, -25},
        {"Electric Tide", "Sol Rune", "Glass Coast", 2022, 4, -26},
        {"Hold Still", "Ari Lux", "First Light", 2024, 3, -27},
        {"Break Free", "Finn Lake", "North Tower", 2026, 1, -28},
    };
}

int number(const char* p) {
    int value = 0;
    for (; *p; ++p) {
        int digit = *p - '0';
        if (digit < 0 || digit > 9 || value > (INT_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    return value;
}

std::string label(const char* text) {
    std::string result;
    auto p = reinterpret_cast<const uint8_t*>(text);
    while (*p) {
        if (*p < 32 || *p == 127 || (*p == ' ' && result.empty())) {
            ++p;
            continue;
        }
        // Preserve accents, but never split a UTF-8 character at the wire limit.
        if ((*p >= 128 && *p < 0xC2) || *p > 0xF4) return {};
        int n = *p < 128 ? 1 : *p < 0xE0 ? 2 : *p < 0xF0 ? 3 : 4;
        for (int i = 1; i < n; ++i) if ((p[i] & 0xC0) != 0x80) return {};
        if ((*p == 0xE0 && p[1] < 0xA0) || (*p == 0xED && p[1] >= 0xA0) ||
            (*p == 0xF0 && p[1] < 0x90) || (*p == 0xF4 && p[1] >= 0x90)) return {};
        if (*p == 0xC2 && p[1] < 0xA0) {
            p += n;
            continue;
        }
        if (result.size() + n > 28) break;
        result.append(reinterpret_cast<const char*>(p), n);
        p += n;
    }
    while (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

void addRow(char* line, std::vector<game::Song>& songs) {
    char* fields[6] = {line};
    for (int i = 1; i < 6; ++i) {
        char* tab = strchr(fields[i - 1], '\t');
        if (!tab) return;
        *tab = 0;
        fields[i] = tab + 1;
    }
    if (strchr(fields[5], '\t')) return;
    int id = number(fields[0]), year = number(fields[1]);
    if (!id || year < 1000 || year > 9999) return;
    for (const auto& song : songs) if (song.mediaId == id) return;
    int genre = 1;
    while (genre < game::genreCount - 1 && strcasecmp(fields[2], game::genres[genre])) ++genre;
    game::Song song{label(fields[3]), label(fields[4]), label(fields[5]), year, genre, id};
    if (!song.title.empty() && !song.artist.empty() && !song.album.empty()) songs.push_back(std::move(song));
}

void readCatalog(std::vector<game::Song>& songs) {
    File file = SD_MMC.open("/groovebolt/songs.tsv");
    if (!file || file.isDirectory()) return;
    char line[256];
    size_t used = 0;
    // Bound both SD work and the internal RAM used by the vector and strings.
    for (size_t i = 0; i < 128 * 1024 && songs.size() < 256; ++i) {
        int c = file.read();
        if (c == '\n' || c < 0) {
            if (used && used < sizeof(line)) {
                line[used] = 0;
                addRow(line, songs);
            }
            if (c < 0) break;
            used = 0;
        } else if (c == 0) {
            used = sizeof(line); // discard malformed or oversized rows through newline
        } else if (used < sizeof(line)) {
            line[used++] = char(c);
        }
    }
}

bool allocateAudio(size_t count) {
    pcm = static_cast<int16_t*>(heap_caps_malloc(count * sizeof(int16_t), MALLOC_CAP_SPIRAM));
    if (!pcm) Serial.println("[media] not enough PSRAM for audio");
    samples = count;
    return pcm != nullptr;
}

// Tab5 is little endian. RIFF fields may be unaligned.
uint16_t le16(const uint8_t* p) {
    return p[0] | (p[1] << 8);
}

uint32_t le32(const uint8_t* p) {
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

bool loadWav(const char* path) {
    File f = SD_MMC.open(path);
    uint8_t header[16];
    if (!f || f.isDirectory() || f.read(header, 12) != 12 ||
        memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4)) return false;
    uint32_t size = le32(header + 4);
    if (size < 4 || f.size() < 12 || size > f.size() - 8) return false;
    uint32_t end = size + 8;
    bool format = false;
    // Skip metadata chunks (including odd-byte padding), not just a fixed 44-byte header.
    for (int chunk = 0; chunk < 64 && f.position() <= end - 8; ++chunk) {
        if (f.read(header, 8) != 8) return false;
        uint32_t n = le32(header + 4);
        uint32_t start = f.position();
        if (start > end || n > end - start || (n & 1) > end - start - n) return false;
        if (!memcmp(header, "fmt ", 4)) {
            if (n < 16 || f.read(header, 16) != 16 ||
                le16(header) != 1 || le16(header + 2) != 1 || // PCM, mono
                le32(header + 4) != rate || le32(header + 8) != 2 * rate ||
                le16(header + 12) != 2 || le16(header + 14) != 16) return false;
            format = true;
        } else if (!memcmp(header, "data", 4)) {
            if (!format || !n || (n & 1) || n > 30 * rate * 2) return false;
            repeats = 1;
            return allocateAudio(n / 2) && f.read(reinterpret_cast<uint8_t*>(pcm), n) == n;
        }
        if (!f.seek(start + n + (n & 1))) return false;
    }
    return false;
}

bool synthesize(unsigned id) {
    // Two bars of plucked pentatonic lead, bass and percussion, looped by the mixer.
    constexpr int scale[] = {0, 3, 5, 7, 10, 12, 15, 17};
    const int step = 30 * rate / (92 + id * 7 % 45);
    if (!allocateAudio(16 * step)) return false;
    repeats = 10;
    uint32_t noise = id;
    float root = 110 * exp2f((id % 12) / 12.0f);
    for (int beat = 0; beat < 16; ++beat) {
        int note = scale[(beat * (1 + id % 3) + (beat >> 2) + id) % 8];
        float lead = 6.283185f * 2 * root * exp2f(note / 12.0f) / rate;
        float bass = 6.283185f * root * (beat < 8 ? 1.0f : 1.5f) / rate;
        for (int i = 0; i < step; ++i) {
            float t = float(i) / step;
            float env = (1 - t) * (1 - t);
            noise = 1664525u * noise + 1013904223u;
            float hit = int(noise >> 16) - 32768;
            float drum = beat % 4 == 0 ? 8000 * sinf(i * (0.032f - 0.012f * t))
                                      : hit * (beat % 4 == 2 ? 0.22f : 0.06f);
            pcm[beat * step + i] = env * (11000 * sinf(i * lead) + 6500 * sinf(i * bass) + env * env * drum);
        }
    }
    return true;
}

bool boundedJpeg(const uint8_t* p, size_t size) {
    if (size < 4 || p[0] != 0xff || p[1] != 0xd8) return false;
    for (size_t i = 2; i + 4 <= size;) {
        if (p[i++] != 0xff) return false;
        uint8_t marker = p[i++];
        size_t len = (p[i] << 8) | p[i + 1];
        if (len < 2 || len > size - i || marker == 0xda) return false;
        if (marker == 0xc0 && len >= 8) { // baseline JPEG
            int h = (p[i + 3] << 8) | p[i + 4];
            int w = (p[i + 5] << 8) | p[i + 6];
            return h && w && h <= 2048 && w <= 2048;
        }
        i += len;
    }
    return false;
}

bool decode(M5Canvas& canvas, const uint8_t* bytes, size_t n) {
    if (!bytes) return false;
    canvas.fillSprite(TFT_BLACK);
    constexpr auto fit = lgfx::v1::textdatum::middle_center;
    if (n >= 33 && !memcmp(bytes, "\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16)) {
        uint32_t w = __builtin_bswap32(le32(bytes + 16));
        uint32_t h = __builtin_bswap32(le32(bytes + 20));
        return w && h && w <= 2048 && h <= 2048 &&
               canvas.drawPng(bytes, n, 0, 0, game::artSize, game::artSize, 0, 0, 0.0f, 0.0f, fit);
    }
    return boundedJpeg(bytes, n) &&
           canvas.drawJpg(bytes, n, 0, 0, game::artSize, game::artSize, 0, 0, 0.0f, 0.0f, fit);
}

bool loadArt(M5Canvas& canvas, int id, bool portrait) {
    char path[48];
    snprintf(path, sizeof(path), "/groovebolt/%d%s.jpg", id, portrait ? "-artist" : "");
    File f = SD_MMC.open(path);
    if (!f || f.isDirectory()) return false;
    size_t n = f.size();
    if (!n || n > 512 * 1024) return false;
    auto jpg = static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM));
    if (!jpg) return false;
    bool ok = f.read(jpg, n) == n && decode(canvas, jpg, n);
    heap_caps_free(jpg);
    return ok;
}

void illustrate(M5Canvas& c, const game::Song& song, bool portrait) {
    const uint16_t ink = c.color565(24, 18, 52);
    const uint16_t paper = c.color565(255, 238, 188);
    const uint16_t palette[] = {0xfaeb, 0x3e9b, 0xfd64, 0x9bf9, 0x86d2, 0xfb95};
    uint16_t color = palette[unsigned(song.year) % 6];
    c.fillSprite(color);
    if (portrait) {
        c.fillCircle(60, 117, 45, ink);
        c.fillCircle(60, 44, 36, ink);
        c.fillRoundRect(35, 24, 50, 58, 23, paper);
        c.fillRoundRect(38, 42, 20, 12, 5, ink);
        c.fillRoundRect(62, 42, 20, 12, 5, ink);
        c.fillRect(55, 45, 10, 3, ink);
        c.fillRoundRect(51, 64, 18, 4, 2, color);
        c.fillRoundRect(18, 39, 13, 26, 5, paper);
        c.fillRoundRect(89, 39, 13, 26, 5, paper);
    } else {
        c.fillCircle(60, 62, 50, ink);
        for (int r = 27; r < 49; r += 5) c.drawCircle(60, 62, r, color);
        c.fillCircle(60, 62, 22, paper);
        c.fillCircle(60, 62, 5, ink);
        c.fillTriangle(112, 8, 99, 12, 78, 65, paper);
    }
    // Hint with a monogram rather than spelling out the answer.
    const auto& name = portrait ? song.artist : song.album;
    char initials[4] = {};
    int count = 0;
    for (size_t i = 0; i < name.size() && count < 3; ++i) {
        if ((!i || name[i - 1] == ' ') && isalnum((unsigned char)name[i]))
            initials[count++] = toupper((unsigned char)name[i]);
    }
    int y = portrait ? 98 : 22;
    c.fillRoundRect(22, y - 16, 76, 32, 6, ink);
    c.setTextColor(paper);
    c.setTextSize(3);
    c.setTextDatum(MC_DATUM);
    c.drawString(initials, 60, y);
}

bool makeArt(const game::Song& song, game::Mode mode, uint16_t* art,
             bool remote = false, const uint8_t* jpg = nullptr, size_t length = 0) {
    M5Canvas canvas;
    canvas.setColorDepth(16);
    canvas.setPsram(true);
    canvas.createSprite(game::artSize, game::artSize);
    auto pixels = reinterpret_cast<const uint8_t*>(canvas.getBuffer());
    if (!pixels) return false;
    bool portrait = mode == game::Mode::Artist;
    bool loaded = remote ? decode(canvas, jpg, length) : song.mediaId > 0 && loadArt(canvas, song.mediaId, portrait);
    if (!loaded) illustrate(canvas, song, portrait);
    // M5Canvas stores 16-bit pixels high byte first; the wire/UI buffer is native.
    for (int i = 0; i < game::artSize * game::artSize; ++i)
        art[i] = (pixels[2 * i] << 8) | pixels[2 * i + 1];
    return true;
}

} // namespace

bool remoteArt(const game::Song& song, game::Mode mode, uint16_t* art, const uint8_t* jpg, size_t length) {
    return makeArt(song, mode, art, true, jpg, length);
}

bool begin() {
    // Codec setup starts a task that also uses I2C. Do not hold the bus lock.
    speakerReady = M5.Speaker.begin();
    if (speakerReady) M5.Speaker.setVolume(80);
    else Serial.println("[media] speaker did not start");
    return speakerReady;
}

bool library(std::vector<game::Song>& songs) {
    songs.clear();
    if (!mounted) {
        SD_MMC.setPowerChannel(-1);
        mounted = SD_MMC.setPins(43, 44, 39, 40, 41, 42) &&
                  SD_MMC.begin("/sdcard", false, false, 20000, 3);
    }
    if (mounted) readCatalog(songs);
    if (!songs.empty()) return true;
    demoLibrary(songs);
    return false;
}

bool prepare(const game::Song& song, game::Mode mode, uint16_t* art) {
    stop();
    // A stop can still be in the mixer queue. Never overwrite its buffer.
    for (int i = 0; pcm && i < 100; ++i) {
        delay(1);
        loop();
    }
    if (pcm || !speakerReady || !art || !song.mediaId) return false;
    if (song.mediaId < 0) {
        if (!synthesize(0u - unsigned(song.mediaId))) return false;
    } else {
        char path[48];
        snprintf(path, sizeof(path), "/groovebolt/%d.wav", song.mediaId);
        if (!loadWav(path)) {
            Serial.printf("[media] missing or invalid %s (mono 16-bit PCM, 22050 Hz, max 30 s)\n", path);
            stop();
            return false;
        }
    }
    if (!makeArt(song, mode, art)) {
        Serial.println("[media] could not allocate art canvas");
        stop();
        return false;
    }
    armed = true;
    return true;
}

bool play() {
    if (!armed) return false;
    armed = false;
    return M5.Speaker.playRaw(pcm, samples, rate, false, repeats, channel);
}

void stop() {
    if (pcm && !armed) M5.Speaker.stop(channel);
    armed = false;
    loop();
}

void loop() {
    // isPlaying(channel) counts both pending and currently playing requests.
    if (pcm && !armed && !M5.Speaker.isPlaying(channel)) {
        heap_caps_free(pcm);
        pcm = nullptr;
    }
}

} // namespace media
