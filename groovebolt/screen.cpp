#include "screen.h"
#include "../src/display_fb.h"
#include "../src/font_ui.h"

#include <cstring>

namespace screen {
namespace {

using namespace game;
using std::string;
using std::to_string;

constexpr int width = 1280, height = 720;
M5Canvas canvas;

constexpr uint16_t rgb(unsigned c) {
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 31);
}
constexpr uint16_t bg = rgb(0x171720), panel = rgb(0x30303e), edge = rgb(0x484857);
constexpr uint16_t paper = rgb(0xfffbed), muted = rgb(0xbabacd), gold = rgb(0xffdf61);
constexpr uint16_t team[] = {rgb(0xff804b), rgb(0x39dfce)};
constexpr uint16_t dim[] = {rgb(0x602f2c), rgb(0x154746)};

struct Box { int x, y, w, h; };
struct Target { Box box; Event event; };
Target targets[32];  // Largest screen: 26 letters, space, backspace, submit.
int targetCount;

// Fit a single line, including long SD metadata and network diagnostics.
void label(const string& s, int x, int cy, int w, uint16_t color = paper,
           const GFXfont& font = fontBrowse, float scale = 1, bool left = false) {
    if (s.empty()) return;
    canvas.setFont(&font);
    canvas.setTextSize(1);
    int pixels = canvas.textWidth(s.c_str());
    if (pixels * scale > w) scale = float(w) / pixels;
    canvas.setTextSize(scale);
    canvas.setTextDatum(left ? ML_DATUM : MC_DATUM);
    canvas.setTextColor(color);
    canvas.drawString(s.c_str(), left ? x : x + w / 2, cy);
}

// Balance long clues and choices over two lines before reducing the type.
void lines(const string& s, Box b, uint16_t color, const GFXfont& font) {
    canvas.setFont(&font);
    canvas.setTextSize(1);
    int cy = b.y + b.h / 2;
    size_t mid = s.size() / 2;
    size_t split = s.rfind(' ', mid), next = s.find(' ', mid);
    if (split == string::npos || (next != string::npos && next - mid < mid - split)) split = next;
    if (canvas.textWidth(s.c_str()) <= b.w || split == string::npos) {
        label(s, b.x, cy, b.w, color, font);
    } else {
        label(s.substr(0, split), b.x, cy - b.h / 4, b.w, color, font);
        label(s.substr(split + 1), b.x, cy + b.h / 4, b.w, color, font);
    }
}

void button(Box b, const string& title, Action action, int value = 0,
            uint16_t fill = panel, uint16_t ink = paper, bool selected = false) {
    if (action != Action::None) targets[targetCount++] = {b, {action, value}};
    canvas.fillRoundRect(b.x, b.y, b.w, b.h, 22, selected ? ink : edge);
    canvas.fillRoundRect(b.x + 3, b.y + 3, b.w - 6, b.h - 6, 19, fill);
    lines(title, {b.x + 14, b.y + 10, b.w - 28, b.h - 20}, ink, fontBrowse);
}

void back() {
    button({40, 574, 388, 110}, "Back to Home", Action::Back);
}

void status(const View& v, int y, const char* fallback = "") {
    label(v.status.empty() ? fallback : v.status, 40, y, 1200, v.status.empty() ? muted : gold, fontUi);
}

void bolt(int x, int y, int r) {
    canvas.fillTriangle(x + r / 2, y - r, x - r * 2 / 3, y + r / 6, x + r / 5, y + r / 6, gold);
    canvas.fillTriangle(x - r / 2, y + r, x + r * 2 / 3, y - r / 6, x - r / 5, y - r / 6, gold);
}

// The vinyl mascot is drawn entirely from primitives, without an asset or SD dependency.
void record(uint16_t accent) {
    constexpr int x = 964, y = 270;
    canvas.fillCircle(x, y - 18, 222, gold);
    canvas.fillCircle(x, y - 18, 203, bg);
    canvas.fillCircle(x, y, 194, paper);
    canvas.fillCircle(x, y, 188, bg);
    for (int r = 140; r < 185; r += 10) canvas.drawCircle(x, y, r, edge);
    canvas.fillCircle(x, y, 129, accent);
    canvas.drawCircle(x, y, 116, gold);
    canvas.fillCircle(x, y + 26, 43, bg);
    canvas.fillCircle(x, y - 1, 49, accent);
    canvas.fillRect(x - 40, y - 30, 80, 11, bg);
    for (int d : {-1, 1}) {
        canvas.fillRoundRect(x + d * 201 - 32, y - 76, 64, 152, 30, accent);
        canvas.fillRoundRect(x + d * 210 - 11, y - 47, 22, 94, 11, gold);
        int lens = x + d * 56;
        canvas.fillRoundRect(lens - 48, y - 46, 96, 66, 25, bg);
        canvas.fillTriangle(lens - 26, y - 6, lens - 5, y - 34, lens + 9, y - 34, paper);
        bolt(x + d * 223, y - d * 160, 49);
    }
}

void home(const View& v) {
    record(team[0]);
    label("MUSIC DUEL   /   4 ROUNDS", 46, 94, 620, gold, fontUi, 1, true);
    label("Groovebolt", 40, 193, 650, paper, fontTitle, 2.35f, true);
    label("Host on one Tab5, join on the other.", 46, 289, 655, paper, fontBrowse, 1, true);
    button({40, 350, 644, 110}, "Spotify + Sonos", Action::Spotify, 0, gold, bg);
    status(v, 516);
    button({40, 574, 388, 110}, "Offline host", Action::Host, 0, team[0], bg);
    button({446, 574, 388, 110}, "Join", Action::Join, 0, team[1], bg);
    button({852, 574, 388, 110}, "Offline solo", Action::Solo);
}

void source(const View& v) {
    label("Spotify + Sonos", 40, 60, 1200, gold, fontTitle);
    bool ready = !v.busy && !v.room.empty();
    button({40, 122, 800, 106}, v.room.empty() ? "Sonos room" : "Room: " + v.room + "   >",
           ready ? Action::Room : Action::None);
    button({860, 122, 380, 106}, "Rescan", v.busy ? Action::None : Action::Scan);
    button({40, 246, 800, 106}, v.playlist.empty() ? "My playlists   >" : v.playlist + "   >",
           ready ? Action::Playlist : Action::None, 0, v.playlist.empty() ? panel : dim[1], paper);
    button({860, 246, 380, 106}, "Search", ready ? Action::Search : Action::None,
           0, v.playlist.empty() ? dim[1] : panel, paper);
    string era = v.config.era ? to_string(v.config.era) + "s" : "All eras";
    button({40, 370, 590, 106}, era + "   >", ready ? Action::Era : Action::None);
    button({650, 370, 590, 106}, v.playlist.empty() ? string(genres[v.config.genre]) + "   >" : "Playlist genres",
           ready && v.playlist.empty() ? Action::Genre : Action::None);
    status(v, 525, "Tap to cycle. Playback interrupts the room and adds to its queue.");
    back();
    button({446, 574, 388, 110}, "Host", ready ? Action::Host : Action::None, 0,
           ready ? team[0] : panel, ready ? bg : muted);
    button({852, 574, 388, 110}, "Solo", ready ? Action::Solo : Action::None, 0,
           ready ? team[1] : panel, ready ? bg : muted);
}

void pairGuest(const View& v) {
    label("Enter Ember's room code", 40, 68, 1200, paper, fontTitle);
    label(v.typed + string(8 - v.typed.size(), '_'), 40, 176, 1200, team[1], fontTitle, 1.5f);
    for (int i = 0; i < 10; ++i) {
        int digit = (i + 1) % 10;
        button({40 + 202 * (i % 5), 260 + 136 * (i / 5), 186, 120}, to_string(digit),
               Action::Key, '0' + digit);
    }
    button({1050, 260, 190, 256}, "Del", Action::Key, 8, edge);
    back();
    bool ready = v.typed.size() == 8;
    button({446, 574, 794, 110}, "Join", ready ? Action::Join : Action::None,
           0, ready ? team[1] : panel, ready ? bg : muted);
}

void setup(const View& v) {
    uint16_t accent = team[v.guest];
    label(v.solo ? "Solo setup" : v.guest ? "Tide  /  Guest" : "Ember  /  Host",
          40, 65, 630, accent, fontTitle, 1.15f, true);
    label(to_string(v.available) + " songs available   /   " + (v.streaming ? "Spotify" : v.demo ? "Demo" : "SD card"),
          702, 65, 538, paper, fontUi);
    label("ERA", 40, 143, 590, muted, fontUi);
    label("GENRE", 650, 143, 590, muted, fontUi);
    string era = v.config.era ? to_string(v.config.era) + "s" : "All eras";
    bool fixed = v.guest || v.streaming;
    string suffix = fixed ? "" : "   >";
    button({40, 174, 590, 106}, era + suffix, fixed ? Action::None : Action::Era);
    button({650, 174, 590, 106}, genres[v.config.genre] + suffix, fixed ? Action::None : Action::Genre);
    label(v.guest ? "ROUND MODES" : "TAP TO TOGGLE MODES", 40, 332, 1200, muted, fontUi);
    for (int i = 0; i < 4; ++i) {
        bool on = v.config.modes & (1 << i);
        int x = 40 + i * 304;
        button({x, 369, 288, 108}, "", v.guest ? Action::None : Action::ToggleMode,
               i, on ? dim[v.guest] : panel, on ? accent : muted, on);
        canvas.drawCircle(x + 37, 423, 14, on ? accent : muted);
        if (on) canvas.fillCircle(x + 37, 423, 9, accent);
        label(modeNames[i], x + 68, 423, 202, on ? accent : muted, fontBrowse, 1, true);
    }
    status(v, 525, v.guest ? "Ember chooses the settings." : v.solo ? "Choose your mix." :
                   v.ready ? "Tide is ready." : "Tap Join on the other Tab5, then Ready.");
    back();
    Box start{446, 574, 794, 110};
    if (v.guest) button(start, v.ready ? "Ready  /  Tap to cancel" : "Ready", Action::Ready, 0, accent, bg);
    else if (v.solo || v.ready) button(start, "Start", Action::Start, 0, accent, bg);
    else button(start, "Waiting for Tide", Action::None, 0, panel, muted);
}

void scoreboard(const View& v) {
    for (int i = 0; i < (v.solo ? 1 : 2); ++i) {
        int x = 32 + i * 222;
        label(teams[i], x, 44, 118, team[i], fontBrowse, 1, true);
        canvas.fillRoundRect(x + 119, 16, 82, 56, 14, panel);
        label(to_string(v.scores[i]), x + 123, 44, 74, paper, fontBrowse);
    }
    string round = to_string(v.round + 1) + " / " + to_string(roundCount);
    if (v.scene == Scene::Playing || v.scene == Scene::Results)
        round += string("    ") + modeNames[int(v.prompt.mode)];
    bolt(501, 45, 23);
    label(round, 534, 44, 416, paper, fontBrowse, 1, true);
    canvas.fillRect(0, 87, width, 7, edge);
    if (v.scene != Scene::Playing) return;
    int remaining = v.prompt.durationMs - v.elapsedMs;
    if (remaining < 0) remaining = 0;
    uint16_t color = remaining <= 3000 ? gold : team[v.guest];
    label(to_string((remaining + 999) / 1000) + " s", 1060, 44, 188, color, fontTitle);
    if (remaining) canvas.fillRect(0, 87, width * remaining / v.prompt.durationMs, 7, color);
}

void artwork(const uint16_t* pixels, int x, int y, int size, int cells = artSize) {
    canvas.fillRoundRect(x - 8, y - 8, size + 16, size + 16, 12, panel);
    if (!pixels) {
        bolt(x + size / 2, y + size / 2, size / 4);
        return;
    }
    // Each reveal grid divides both 120 and the output size. Sample the center of
    // each cell and expand one scanline at a time into M5GFX's big-endian sprite.
    int step = artSize / cells, block = size / cells;
    auto* dst = reinterpret_cast<uint16_t*>(canvas.getBuffer()) + y * width + x;
    for (int row = 0; row < cells; ++row) {
        const auto* src = pixels + (row * step + step / 2) * artSize + step / 2;
        for (int col = 0; col < cells; ++col) {
            uint16_t pixel = __builtin_bswap16(src[col * step]);
            for (int k = 0; k < block; ++k) dst[col * block + k] = pixel;
        }
        for (int k = 1; k < block; ++k) std::memcpy(dst + k * width, dst, size * sizeof(uint16_t));
        dst += block * width;
    }
}

void choices(const View& v, bool open) {
    const Prompt& p = v.prompt;
    bool timeline = p.mode == Mode::Timeline;
    if (timeline) {
        artwork(v.art, 48, 132, 240);
        lines(p.question, {328, 132, 904, 128}, paper, fontTitle);
        lines(p.hint, {328, 270, 904, 94}, muted, fontBrowseBody);
        canvas.fillRect(184, 426, 912, 4, edge);
    } else {
        constexpr int cells[] = {5, 10, 15, 30, 60, 120};
        bool cover = p.mode == Mode::Cover;
        int step = cover ? revealStep(v.elapsedMs) : 5;
        artwork(v.art, 44, 128, 480, cells[step]);
        if (cover) {
            for (int i = 0; i < 6; ++i)
                canvas.fillRoundRect(44 + 82 * i, 628, 70, 10, 5, i <= step ? team[v.guest] : edge);
        }
        lines(p.question, {558, 107, 682, 122}, paper, fontTitle);
        lines(p.hint, {558, 232, 682, 84}, muted, fontBody);
    }
    for (int i = 0; i < 4; ++i) {
        Box b = timeline ? Box{40 + i * 304, 466, 288, 144}
                         : Box{558 + (i % 2) * 350, 334 + (i / 2) * 150, 332, 134};
        if (timeline) {
            canvas.fillCircle(b.x + b.w / 2, 428, 16, gold);
            canvas.fillCircle(b.x + b.w / 2, 428, 10, bg);
        }
        const Answer& mine = v.answers[v.guest];
        bool chosen = mine.elapsedMs >= 0 && mine.text == p.choices[i];
        button(b, p.choices[i], open ? Action::Pick : Action::None, i,
               chosen ? dim[v.guest] : panel, chosen ? team[v.guest] : open ? paper : muted, chosen);
    }
}

void keyboard(const View& v, bool open) {
    label(v.prompt.question, 30, 136, 1220, paper, fontTitle);
    label(v.prompt.hint, 30, 186, 1220, muted, fontUi);
    const auto& mine = v.answers[v.guest];
    const auto& text = mine.elapsedMs >= 0 ? mine.text : v.typed;
    canvas.fillRoundRect(25, 217, 1230, 78, 17, rgb(0x252532));
    canvas.fillRect(25, 291, 1230, 4, team[v.guest]);
    label(text.empty() ? "Type your answer" : text, 45, 255, 1190, text.empty() ? muted : paper, fontBrowse);
    constexpr const char* rows[] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    Action key = open ? Action::Key : Action::None;
    uint16_t ink = open ? paper : muted;
    for (int r = 0; r < 3; ++r) {
        for (int i = 0; rows[r][i]; ++i) {
            char ch = rows[r][i];
            button({25 + 124 * i, 310 + r * 114, 114, 104}, string(1, ch), key, ch, panel, ink);
        }
    }
    button({1141, 424, 114, 104}, "Del", key, 8, edge, ink);
    button({893, 538, 164, 104}, "Space", key, ' ', edge, ink);
    bool submit = open && text.find_first_not_of(' ') != string::npos;
    button({1067, 538, 188, 104}, "Submit", submit ? Action::Submit : Action::None,
           0, submit ? team[v.guest] : panel, submit ? bg : muted);
}

void playing(const View& v) {
    scoreboard(v);
    bool locked = v.answers[v.guest].elapsedMs >= 0;
    bool open = !locked && v.elapsedMs < v.prompt.durationMs;
    if (v.prompt.mode == Mode::Keyboard) keyboard(v, open);
    else choices(v, open);
    label(locked ? "Locked in" : open ? teams[v.guest] : "Time's up", 32, 679, 196, team[v.guest]);
    label(v.status.empty() && open ? "One answer per round" : v.status, 248, 679, 998, gold, fontUi);
}

void results(const View& v) {
    scoreboard(v);
    artwork(v.art, 48, 125, 120);
    label(v.streaming ? "CORRECT ANSWER   /   Spotify" : "CORRECT ANSWER", 206, 134, 1034, gold, fontUi, 1, true);
    label(v.solution, 206, 188, 1034, paper, fontTitle, 1, true);
    label(v.credit, 206, 239, 1034, muted, fontBody, 1, true);
    for (int i = 0; i < (v.solo ? 1 : 2); ++i) {
        const Answer& a = v.answers[i];
        int y = v.solo ? 390 : 331 + i * 118;
        canvas.fillRoundRect(40, y - 52, 1200, 104, 20, panel);
        label(teams[i], 60, y, 140, team[i]);
        lines(a.elapsedMs < 0 ? "No answer" : a.text, {222, y - 43, 502, 86}, paper, fontUi);
        if (a.elapsedMs >= 0) label(to_string(a.elapsedMs) + " ms", 740, y, 168, muted, fontUi);
        label("+" + to_string(a.points), 922, y, 120, a.points ? rgb(0x8df6ab) : muted);
        label(to_string(v.scores[i]) + " total", 1060, y, 156, paper, fontUi);
    }
    status(v, 539);
    if (v.guest) label("Waiting for the host", 40, 632, 1200, team[1]);
    else if (v.busy) label("Ending clip...", 40, 632, 1200, muted);
    else button({40, 578, 1200, 106}, v.round + 1 == roundCount ? "Final scores" : "Next round",
                Action::Next, 0, team[0], bg);
}

void finalScores(const View& v) {
    int winner = v.scores[1] > v.scores[0] ? 1 : 0;
    bool tie = v.scores[0] == v.scores[1];
    record(v.solo || tie ? gold : team[winner]);
    label("FINAL SCORES", 46, 72, 630, gold, fontUi, 1, true);
    label(v.solo ? "Solo complete!" : tie ? "It's a tie!" : string(teams[winner]) + " wins!",
          40, 160, 650, paper, fontTitle, 1.8f, true);
    for (int i = 0; i < (v.solo ? 1 : 2); ++i) {
        int y = v.solo ? 350 : 290 + 120 * i;
        canvas.fillRoundRect(40, y - 52, 630, 104, 20, panel);
        label(teams[i], 68, y, 300, team[i], fontTitle, 1, true);
        label(to_string(v.scores[i]) + " pts", 401, y, 246, paper, fontTitle);
    }
    status(v, 516);
    back();
    if (v.guest) label("Waiting for the host", 446, 629, 794, team[1]);
    else button({446, 574, 794, 110}, "Play again", Action::Again, 0, team[0], bg);
}

}  // namespace

bool begin() {
    M5.Display.setRotation(3);
    M5.Display.setBrightness(200);
    canvas.setColorDepth(16);
    canvas.setPsram(true);
    canvas.createSprite(width, height);
    return canvas.getBuffer() != nullptr;
}

void draw(const game::View& v) {
    using game::Scene;
    targetCount = 0;
    if (!canvas.getBuffer()) return;
    canvas.fillSprite(bg);
    switch (v.scene) {
        case Scene::Home: home(v); break;
        case Scene::Source: source(v); break;
        case Scene::Pair: pairGuest(v); break;
        case Scene::Connecting:
        case Scene::Lost:
        case Scene::Loading:
            bolt(640, 159, 84);
            label(v.scene == Scene::Lost ? "Game stopped" :
                  v.scene == Scene::Loading ? "Loading round..." : "Connecting...",
                  40, 324, 1200, paper, fontTitle, 1.5f);
            status(v, 435);
            if (v.scene != Scene::Loading || v.streaming) back();
            break;
        case Scene::Setup: setup(v); break;
        case Scene::Countdown:
            scoreboard(v);
            label("GET READY", 40, 204, 1200, gold);
            label(to_string((999 - v.elapsedMs) / 1000), 40, 407, 1200, team[v.guest], fontTitle, 5);
            status(v, 626);
            break;
        case Scene::Playing: playing(v); break;
        case Scene::Results: results(v); break;
        case Scene::Final: finalScores(v); break;
    }
    fb::push(canvas, 0, 0);
}

game::Event tap(int x, int y) {
    for (int i = 0; i < targetCount; ++i) {
        const Box& b = targets[i].box;
        if (x < b.x || x >= b.x + b.w || y < b.y || y >= b.y + b.h) continue;
        auto event = targets[i].event;
        if (event.action == game::Action::Pick || event.action == game::Action::Submit) targetCount = 0;
        return event;
    }
    return {};
}

}  // namespace screen
