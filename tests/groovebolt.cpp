// Build on a desktop; no ESP-IDF or network access needed.
#include "../groovebolt/session.h"

#include <cassert>
#include <cstdio>
#include <deque>
#include <set>

using namespace game;

const std::vector<Song> library = {
    {"Night Sun", "Ash", "One", 1970, 1, 1},
    {"Higher", "Beta", "Two", 1972, 1, 2},
    {"Quiet Sea", "Cass", "Three", 1975, 1, 3},
    {"Rain", "Dusk", "Four", 1979, 1, 4},
    {"Why?", "Dusk", "Four", 1969, 2, 5},
};

void generation() {
    Config c{1970, 1, 15};
    assert(eligible(library, c) == 4);
    Round deck[4];
    std::string error;
    for (int mask = 1; mask < 16; ++mask) {
        c.modes = mask;
        for (int seed = 1; seed < 50; ++seed) {
            assert(generate(library, c, seed, deck, error));
            std::set<int> used;
            int seen = 0;
            for (auto& r : deck) {
                assert(used.insert(r.song).second && r.song < 4);
                seen |= 1 << int(r.prompt.mode);
                if (r.prompt.mode == Mode::Keyboard) {
                    assert(r.solution.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos);
                } else {
                    std::set<std::string> options(r.prompt.choices, r.prompt.choices + 4);
                    assert(options.size() == 4 && options.count(r.solution) && !options.count(""));
                    if (r.prompt.mode == Mode::Timeline) assert(r.solution == r.prompt.choices[r.song]);
                }
            }
            assert(seen == mask);
        }
    }
    for (auto invalid : {Config{1960, 0, 1}, Config{0, 0, 0}, Config{1970, 2, 1}})
        assert(!generate(library, invalid, 1, deck, error) && !error.empty());
    auto small = library;
    small.erase(small.begin());
    assert(!generate(small, {0, 0, 8}, 1, deck, error));
    assert(!generate(small, {0, 0, 2}, 1, deck, error));
    assert(!generate(small, {0, 0, 4}, 1, deck, error));
    assert(generate(small, {0, 0, 9}, 1, deck, error));
    for (int i = 0; i < 24000; ++i) assert(revealStep(i) == i / 4000);
}

void scoring() {
    for (int delta : {-101, -100, 0, 100, 101}) {
        View v;
        v.scene = Scene::Playing;
        v.prompt.mode = Mode::Keyboard;
        assert(!answer(v, 0, "SUN", -1));
        assert(!answer(v, 0, "SUN", 20000));
        assert(answer(v, 0, "SUN", 1100));
        assert(!answer(v, 0, "BAD", 1200));
        assert(answer(v, 1, "SUN", 1100 + delta));
        score(v, "SUN");
        score(v, "SUN");
        assert(v.scores[0] == (delta < -100 ? 100 : 125));
        assert(v.scores[1] == (delta > 100 ? 100 : 125));
    }
}

struct MockTablet : Device {
    int64_t clock = 0;
    bool playing = false, canLoad = true, canPlay = true;
    std::deque<Packet> sent;
    uint16_t art[artSize * artSize]{};
    int64_t now() override { return clock; }
    bool send(const Packet& p, const uint16_t* pixels) override {
        assert(p.valid() && (pixels != nullptr) == (p.kind == Kind::Prepare));
        sent.push_back(p);
        return true;
    }
    bool load(const Song&, Mode, uint16_t*) override { return canLoad; }
    bool sound(bool play) override {
        playing = play && canPlay;
        return !play || playing;
    }
    void deliver(Session& receiver) {
        while (!sent.empty()) {
            auto p = sent.front();
            sent.pop_front();
            receiver.receive(p);
        }
    }
};

struct Pair {
    MockTablet a, b;
    Session host{a}, guest{b};
    Pair() {
        a.clock = 40000;
        b.clock = (1LL << 32) - 1800; // cross a timestamp wrap during the countdown
        host.songs = library;
        host.connected(false, false, a.art);
        guest.connected(true, false, b.art);
        step();
        assert(guest.view.scene == Scene::Setup);
    }
    void step(int ms = 5) {
        a.clock += ms;
        b.clock += ms;
        host.tick();
        guest.tick();
        a.deliver(guest);
        b.deliver(host);
    }
    void start() {
        guest.input({Action::Ready}, b.clock, 0);
        step();
        host.input({Action::Start}, a.clock, 5);
    }
    void waitForRound() {
        for (int n = 0; n < 400 && guest.view.scene != Scene::Playing; ++n) step(10);
        step(20);
        assert(host.view.scene == Scene::Playing && guest.view.scene == Scene::Playing);
        assert(host.view.prompt.mode == guest.view.prompt.mode);
        assert(a.playing && !b.playing);
        assert(std::abs(host.view.elapsedMs - guest.view.elapsedMs) <= 10);
    }
};

void match() {
    Pair pair;
    auto& h = pair.host;
    auto& g = pair.guest;
    g.input({Action::Ready}, pair.b.clock, 0);
    pair.step();
    assert(h.view.ready);
    h.input({Action::Genre}, pair.a.clock, 0);
    pair.step();
    assert(!h.view.ready && !g.view.ready && g.view.available == 4);
    pair.start();
    for (int i = 0; i < roundCount; ++i) {
        pair.waitForRound();
        assert(g.view.round == i && int(g.view.prompt.mode) == i);
        if (i == 3) {
            for (char ch : std::string("SUN")) g.input({Action::Key, ch}, pair.b.clock, 0);
            g.input({Action::Key, 8}, pair.b.clock, 0);
            assert(g.view.typed == "SU");
            g.input({Action::Submit}, pair.b.clock, 0);
        } else if (i != 2) {
            int pick = 0;
            if (i == 0) {
                for (const auto& song : library)
                    if (g.view.prompt.hint == song.artist && song.genre == 1)
                        pick = (song.year % 10 + 1) / 3;
            }
            g.input({Action::Pick, pick}, pair.b.clock, 0);
            // Guest tapped first, but its packet arrives after the host's tap.
            pair.a.clock += 200;
            pair.b.clock += 200;
            h.input({Action::Pick, pick}, pair.a.clock, 0);
            assert(g.view.answers[0].elapsedMs == -1);
        }
        for (int n = 0; n < 320 && g.view.scene != Scene::Results; ++n) pair.step(100);
        assert(h.view.scene == Scene::Results && g.view.scene == Scene::Results);
        assert(!pair.a.playing && g.view.solution == h.view.solution);
        if (i == 0) assert(g.view.answers[0].points == 100 && g.view.answers[1].points == 125);
        if (i == 2) assert(!g.view.answers[0].points && !g.view.answers[1].points);
        for (int team : {0, 1}) {
            assert(g.view.scores[team] == h.view.scores[team]);
            assert(g.view.answers[team].elapsedMs == h.view.answers[team].elapsedMs);
        }
        h.input({Action::Next}, pair.a.clock, 0);
        pair.step();
    }
    assert(h.view.scene == Scene::Final && g.view.scene == Scene::Final);
    h.input({Action::Again}, pair.a.clock, 0);
    pair.step();
    assert(g.view.scene == Scene::Setup && !g.view.ready && !g.view.scores[0] && !g.view.scores[1]);
}

void failures() {
    Pair pair;
    pair.start();
    pair.waitForRound();
    pair.a.clock += 8100;
    pair.host.tick();
    assert(pair.host.view.scene == Scene::Lost && !pair.a.playing);
    Packet bad;
    bad.fields[2][79] = 'x';
    pair.guest.receive(bad);
    assert(pair.guest.view.scene == Scene::Lost);
    MockTablet device;
    Session solo(device);
    solo.songs = library;
    solo.connected(false, true, device.art);
    solo.input({Action::Start}, 0, 4);
    device.clock += 3000;
    solo.tick();
    solo.input({Action::Pick, 1}, device.clock + 100, 0);
    solo.tick();
    assert(solo.view.scene == Scene::Results && !device.playing);
    device.canLoad = false;
    solo.input({Action::Next}, device.clock, 0);
    assert(solo.view.scene == Scene::Lost);
    device.canLoad = true;
    device.canPlay = false;
    solo.connected(false, true, device.art);
    solo.input({Action::Start}, device.clock, 0);
    device.clock += 3000;
    solo.tick();
    assert(solo.view.scene == Scene::Lost && !solo.view.scores[0]);
}

int main() {
    generation();
    scoring();
    match();
    failures();
    puts("Groovebolt: deck, scoring, two-tablet match, solo and fault cases passed");
}
