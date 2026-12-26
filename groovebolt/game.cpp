#include "game.h"

#include <algorithm>
#include <random>

namespace game {
namespace {

bool matches(const Song& s, Config c) {
    return (!c.era || s.year / 10 * 10 == c.era) && (!c.genre || s.genre == c.genre);
}

std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    return s;
}

std::string lastWord(const Song& s) {
    auto word = upper(s.title.substr(s.title.find_last_of(' ') + 1));
    if (word.size() < 2 || word.size() > 12 || word.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos)
        return {};
    return word;
}

bool choices(Round& r, const std::vector<Song>& songs, std::minstd_rand& rng) {
    auto& opt = r.prompt.choices;
    opt[0] = r.solution;
    int count = 1;
    // Outside-set distractors keep narrow genre or decade filters playable.
    size_t start = rng() % songs.size();
    for (size_t i = 0; i < songs.size() && count < 4; ++i) {
        const Song& s = songs[(start + i) % songs.size()];
        const auto& text = r.prompt.mode == Mode::Artist ? s.artist : s.album;
        if (!text.empty() && std::none_of(opt, opt + count, [&](auto& a) { return upper(a) == upper(text); }))
            opt[count++] = text;
    }
    std::shuffle(opt, opt + 4, rng);
    return count == 4;
}

} // namespace

int eligible(const std::vector<Song>& songs, Config config) {
    return std::count_if(songs.begin(), songs.end(), [config](auto& s) { return matches(s, config); });
}

bool generate(const std::vector<Song>& songs, Config config, uint32_t seed,
              Round (&deck)[roundCount], std::string& error) {
    std::minstd_rand rng(seed);
    std::vector<int> pool;
    for (size_t i = 0; i < songs.size(); ++i)
        if (matches(songs[i], config)) pool.push_back(i);
    if (pool.size() < roundCount) {
        error = "Need 4 tracks. Try a wider era or genre.";
        return false;
    }
    std::shuffle(pool.begin(), pool.end(), rng);
    std::vector<Mode> modes;
    for (int m = 0; m < 4; ++m)
        if (config.modes & (1 << m)) modes.push_back(Mode(m));
    if (modes.empty()) {
        error = "Select at least one mode.";
        return false;
    }
    for (int i = 0; i < roundCount; ++i) {
        deck[i] = {};
        deck[i].prompt.mode = modes[i % modes.size()];
    }
    // Assign the scarce, keyboard-compatible tracks before the other modes.
    for (bool typing : {true, false}) {
        for (auto& r : deck) {
            if ((r.prompt.mode == Mode::Keyboard) != typing) continue;
            auto it = std::find_if(pool.begin(), pool.end(), [&](int i) {
                return !typing || !lastWord(songs[i]).empty();
            });
            if (it == pool.end()) {
                error = "Not enough typeable titles. Turn off Keyboard.";
                return false;
            }
            r.song = *it;
            pool.erase(it);
        }
    }
    for (auto& r : deck) {
        auto& p = r.prompt;
        const Song& s = songs[r.song];
        if (p.mode == Mode::Timeline) {
            int base = s.year / 10 * 10;
            auto& opt = p.choices;
            opt[0] = "Before " + std::to_string(base + 2);
            opt[1] = std::to_string(base + 2) + " - " + std::to_string(base + 4);
            opt[2] = std::to_string(base + 5) + " - " + std::to_string(base + 7);
            opt[3] = "From " + std::to_string(base + 8);
            r.solution = opt[(s.year - base + 1) / 3];
            p.question = "When was " + s.title + " released?";
            p.hint = s.artist;
            if (s.mediaId < 0) p.hint += "  /  One year after " + std::to_string(s.year - 1);
        } else if (p.mode == Mode::Keyboard) {
            p.durationMs = 30000;
            r.solution = lastWord(s);
            std::string letters = r.solution;
            std::shuffle(letters.begin(), letters.end(), rng);
            if (letters == r.solution) std::rotate(letters.begin(), letters.begin() + 1, letters.end());
            p.question = s.title.substr(0, s.title.size() - letters.size()) + std::string(letters.size(), '_');
            p.hint = "Unscramble: " + letters;
        } else {
            if (p.mode == Mode::Cover) {
                p.durationMs = 24000;
                p.question = "Name the album";
                p.hint = s.artist + "  /  Sharper every 4s";
                r.solution = s.album;
            } else {
                p.question = "Who performs this track?";
                p.hint = s.title;
                r.solution = s.artist;
            }
            if (!choices(r, songs, rng)) {
                error = "Need 4 different artists or albums in library.";
                return false;
            }
        }
    }
    error.clear();
    return true;
}

bool answer(View& v, int player, const std::string& text, int ms) {
    if (v.scene != Scene::Playing || player < 0 || player > 1 || ms < 0 || ms >= v.prompt.durationMs ||
        v.answers[player].elapsedMs >= 0 || text.empty()) return false;
    if (v.prompt.mode == Mode::Keyboard) {
        if (text.size() > 12 || text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ ") != std::string::npos)
            return false;
    } else {
        auto& opt = v.prompt.choices;
        if (std::find(opt, opt + 4, text) == opt + 4) return false;
    }
    v.answers[player] = {text, ms, 0};
    return true;
}

void score(View& v, const std::string& solution) {
    if (v.scene != Scene::Playing) return;
    v.scene = Scene::Results;
    v.solution = solution;
    int best = v.prompt.durationMs;
    for (auto& a : v.answers)
        if (a.elapsedMs >= 0 && a.text == solution) best = std::min(best, a.elapsedMs);
    for (int i = 0; i < 2; ++i) {
        auto& a = v.answers[i];
        if (a.elapsedMs >= 0 && a.text == solution) {
            a.points = 100 + (!v.solo && a.elapsedMs - best <= tieMs ? 25 : 0);
            v.scores[i] += a.points;
        }
    }
}

int revealStep(int ms) { return std::max(0, std::min(5, ms / 4000)); }

} // namespace game
