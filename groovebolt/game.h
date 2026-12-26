#pragma once

#include <stdint.h>
#include <string>
#include <vector>

namespace game {

enum class Mode : uint8_t { Timeline, Artist, Cover, Keyboard };
enum class Scene { Home, Pair, Connecting, Setup, Loading, Countdown, Playing, Results, Final, Lost, Source };
enum class Action { None, Host, Join, Solo, Back, Era, Genre, ToggleMode, Ready, Start, Pick, Key, Submit,
                    Next, Again, Spotify, Room, Playlist, Search, Scan };
constexpr int artSize = 120;
constexpr int roundCount = 4;
constexpr int tieMs = 100;
constexpr int graceMs = 500;
constexpr const char* modeNames[] = {"Timeline", "Artist", "Cover", "Keyboard"};
constexpr const char* genres[] = {"All genres", "Rock", "Pop", "Soul", "Electronic", "Other"};
constexpr int genreCount = sizeof(genres) / sizeof(*genres);
constexpr const char* teams[] = {"Ember", "Tide"};

struct Song {
    std::string title, artist, album;
    int year = 0, genre = 0;
    int mediaId = 0;
};

struct Config {
    int era = 0;  // 0 = all, otherwise 1960, 1970, ..., 2020
    int genre = 0;
    int modes = 15;  // one bit per Mode
};

struct Prompt {
    Mode mode = Mode::Timeline;
    std::string question, hint;
    std::string choices[4];
    int durationMs = 20000;
};

struct Answer {
    std::string text;
    int elapsedMs = -1;  // no answer
    int points = 0;
};

struct View {
    Scene scene = Scene::Home;
    bool guest = false, solo = false, ready = false, demo = true;
    bool streaming = false, busy = false;
    std::string room, playlist;
    std::string status;
    Config config;
    int available = 0;
    int round = 0;  // zero based
    Prompt prompt;
    const uint16_t* art = nullptr;  // row-major native RGB565
    int elapsedMs = 0;  // negative during countdown
    int scores[2] = {};
    Answer answers[2];  // own lock visible immediately, both visible in results
    std::string typed;
    std::string solution, credit;  // result only
};

struct Event {
    Action action = Action::None;
    int value = 0;  // ToggleMode & Pick: 0..3, Key: ASCII (8 = backspace)
};

struct Round {
    int song = -1;
    Prompt prompt;
    std::string solution;
};

int eligible(const std::vector<Song>& songs, Config config);
bool generate(const std::vector<Song>& songs, Config config, uint32_t seed,
              Round (&deck)[roundCount], std::string& error);
bool answer(View& view, int player, const std::string& text, int ms);
void score(View& view, const std::string& solution);
int revealStep(int elapsedMs);

} // namespace game
