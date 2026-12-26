// Build on a desktop; no ESP-IDF or network access needed.
#include "../groovebolt/session.h"

#include <algorithm>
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
    Remote state = Remote::Ready;
    int starts = 0, pauses = 0;
    std::deque<Packet> sent;
    uint16_t art[artSize * artSize]{};
    int64_t now() override { return clock; }
    bool send(const Packet& p, const uint16_t* pixels) override {
        assert(p.valid() && (pixels != nullptr) == (p.kind == Kind::Prepare));
        sent.push_back(p);
        return true;
    }
    bool load(const Song&, Mode mode, uint16_t* pixels) override {
        pixels[0] = mode == Mode::Artist ? 0x1234 : 0xabcd;
        return canLoad;
    }
    Remote remote() override { return state; }
    bool sound(bool play) override {
        if (play) ++starts;
        else ++pauses;
        playing = play && canPlay;
        return !play || playing;
    }
    void deliver(Session& receiver, MockTablet& device) {
        while (!sent.empty()) {
            auto p = sent.front();
            sent.pop_front();
            if (p.kind == Kind::Prepare) {
                std::copy(art, art + artSize * artSize, device.art);
            }
            receiver.receive(p);
        }
    }
};

struct Pair {
    MockTablet a, b;
    Session host{a}, guest{b};
    Pair(bool online = false) {
        a.clock = 40000;
        b.clock = (1LL << 32) - 1800; // cross a timestamp wrap during the countdown
        host.songs = library;
        host.connected(false, false, a.art, online);
        guest.connected(true, false, b.art);
        step();
        assert(guest.view.scene == Scene::Setup);
    }
    void step(int ms = 5) {
        a.clock += ms;
        b.clock += ms;
        host.tick();
        guest.tick();
        a.deliver(guest, b);
        b.deliver(host, a);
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

void streaming() {
    Pair pair(true);
    auto& h = pair.host;
    auto& g = pair.guest;
    assert(h.view.streaming && g.view.streaming);
    h.input({Action::Genre}, pair.a.clock, 0);
    h.input({Action::ToggleMode, 0}, pair.a.clock, 0); // artist, cover, keyboard
    assert(h.view.config.genre == 0);
    pair.step();
    pair.a.state = Remote::Pending;
    pair.start();
    for (int i = 0; i < 12; ++i) pair.step(900); // artwork outlasts heartbeat timeout
    assert(h.view.scene == Scene::Loading && g.view.scene == Scene::Loading);
    assert(!pair.a.starts);
    pair.a.state = Remote::Ready;
    for (int i = 0; i < 40 && !pair.a.starts; ++i) pair.step();
    assert(pair.a.starts == 1 && !pair.b.starts);
    assert(g.view.prompt.mode == Mode::Artist && g.view.art[0] == 0x1234);
    pair.a.state = Remote::Pending;
    for (int i = 0; i < 15; ++i) pair.step(750); // Sonos still buffering
    assert(h.view.scene == Scene::Loading && g.view.scene == Scene::Loading);
    g.input({Action::Pick, 0}, pair.b.clock, 0);
    h.input({Action::Pick, 1}, pair.a.clock, 0);
    assert(h.view.answers[0].elapsedMs == -1 && g.view.answers[1].elapsedMs == -1);
    pair.a.state = Remote::Ready;
    pair.step();
    assert(h.view.scene == Scene::Countdown && g.view.scene == Scene::Countdown);
    pair.waitForRound();
    assert(pair.a.starts == 1 && h.view.elapsedMs < 100);
    pair.a.state = Remote::Pending;
    h.input({Action::Pick, 2}, pair.a.clock, 0);
    g.input({Action::Pick, 2}, pair.b.clock, 0);
    pair.step();
    pair.step();
    assert(pair.a.pauses == 1 && h.view.busy && g.view.scene == Scene::Results);
    h.input({Action::Next}, pair.a.clock, 0);
    assert(h.view.scene == Scene::Results);
    pair.a.state = Remote::Ready;
    pair.step();
    h.input({Action::Next}, pair.a.clock, 0);
    pair.waitForRound();
    assert(pair.a.starts == 2 && g.view.prompt.mode == Mode::Cover && g.view.art[0] == 0xabcd);
    for (int i = 0; i < 22; ++i) {
        pair.step(1000);
        assert(revealStep(h.view.elapsedMs) == revealStep(g.view.elapsedMs));
    }
    h.lost("disconnect");
    assert(!pair.a.playing && pair.a.pauses == 2);
}

void failedStart() {
    for (Remote state : {Remote::Pending, Remote::Failed}) {
        Pair pair(true);
        pair.start();
        for (int i = 0; i < 40 && !pair.a.starts; ++i) pair.step();
        pair.a.state = state;
        for (int i = 0; i < 30 && pair.host.view.scene != Scene::Lost; ++i) pair.step(950);
        assert(pair.host.view.scene == Scene::Lost && !pair.a.playing);
        assert(!pair.host.view.scores[0] && !pair.host.view.scores[1]);
        assert(pair.guest.view.scene == Scene::Loading); // socket teardown follows
    }
}

void soloStream() {
    MockTablet device;
    Session solo(device);
    solo.songs = library;
    solo.connected(false, true, device.art, true, {1970, 1, 1});
    assert(solo.view.available == 4 && solo.view.config.modes == 1);
    solo.input({Action::Start}, 0, 10);
    solo.tick(); // artwork ready
    assert(device.starts == 1 && device.sent.empty());
    device.clock += 12345;
    solo.tick(); // Sonos confirmed
    assert(solo.view.scene == Scene::Countdown && solo.view.elapsedMs == -2000);
    device.clock += 2000;
    solo.tick();
    assert(solo.view.scene == Scene::Playing && !solo.view.elapsedMs);
    device.clock += 20000;
    solo.tick();
    assert(!device.playing && device.pauses == 1 && solo.view.scene == Scene::Results);
    device.state = Remote::Failed;
    solo.tick();
    assert(solo.view.scene == Scene::Lost && !solo.view.scores[0]);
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
    streaming();
    failedStart();
    soloStream();
    failures();
    puts("Groovebolt: offline and streaming matches, delayed starts, scoring and fault cases passed");
}
