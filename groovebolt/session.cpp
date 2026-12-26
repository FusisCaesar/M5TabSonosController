#include "session.h"

#include <algorithm>

namespace game {

bool Packet::valid() const {
    if (version != protocol || kind < Kind::Setup || kind > Kind::Wait) return false;
    for (auto& field : fields)
        if (field[sizeof(field) - 1]) return false;
    return true;
}

void Packet::set(int index, const std::string& text) {
    text.copy(fields[index], sizeof(fields[index]) - 1);
}

void Session::connected(bool guest, bool solo, uint16_t* artBuffer, bool streaming, Config source) {
    view = {};
    view.guest = guest;
    view.solo = solo;
    view.streaming = streaming;
    view.config = source;
    waiting = Wait::None;
    view.art = pixels = artBuffer;
    view.scene = Scene::Connecting;
    view.status = "Waiting for game settings...";
    serial = 0;
    lastReceived = lastSent = io.now();
    dirty = true;
    if (!guest) setup();
}

void Session::lost(const std::string& message) {
    waiting = Wait::None;
    if (!view.guest) io.sound(false);
    view.scene = Scene::Lost;
    view.status = message;
    dirty = true;
}

void Session::send(Packet& p) {
    if (view.solo) return;
    p.serial = serial;
    lastSent = io.now();
    if (!io.send(p, p.kind == Kind::Prepare ? pixels : nullptr)) lost("Connection lost. Join again.");
}

void Session::setup() {
    ++serial;
    auto& v = view;
    v.scene = Scene::Setup;
    v.ready = false;
    v.status.clear();
    v.demo = !songs.empty() && songs.front().mediaId < 0;
    v.available = eligible(songs, v.config);
    v.scores[0] = v.scores[1] = 0;
    dirty = true;
    Packet p;
    p.kind = Kind::Setup;
    p.data[0] = v.config.era;
    p.data[1] = v.config.genre;
    p.data[2] = v.config.modes;
    p.data[3] = v.available;
    p.data[4] = v.demo;
    p.data[5] = v.streaming;
    send(p);
}

static void clearRound(View& v) {
    v.scene = Scene::Loading;
    v.status = "Preparing the next track...";
    v.typed.clear();
    v.answers[0] = v.answers[1] = {};
    v.solution.clear();
    v.credit.clear();
    v.elapsedMs = 0;
}

void Session::prepare() {
    auto& v = view;
    auto& r = deck[v.round];
    clearRound(v);
    v.prompt = r.prompt;
    dirty = true;
    if (v.streaming) {
        Packet wait;
        wait.kind = Kind::Wait;
        send(wait);
        if (v.scene == Scene::Lost) return;
    }
    ++serial;
    if (!io.load(songs[r.song], r.prompt.mode, pixels)) {
        lost(v.streaming ? "Spotify track unavailable." : "Track unavailable. Check the WAV file and card.");
        return;
    }
    if (v.streaming) {
        waiting = Wait::Artwork;
        deadline = io.now() + 45000;
        v.status = "Loading Spotify artwork...";
        return;
    }
    sharePrompt();
}

void Session::sharePrompt() {
    auto& v = view;
    auto& r = deck[v.round];
    if (v.solo) return clocksReady();
    Packet p;
    p.kind = Kind::Prepare;
    p.data[0] = v.round;
    p.data[1] = int(r.prompt.mode);
    p.data[2] = r.prompt.durationMs;
    p.set(0, r.prompt.question);
    p.set(1, r.prompt.hint);
    for (int i = 0; i < 4; ++i) p.set(i + 2, r.prompt.choices[i]);
    send(p);
    if (v.scene == Scene::Lost) return;
    samples = 0;
    bestRtt = 10000;
    probe();
}

void Session::clocksReady() {
    if (!view.streaming) return arm();
    // Playback is intentionally audible before GO. Do not start a timer from
    // the Play request, or accept input while the speaker is buffering.
    view.status = "Waiting for Sonos playback...";
    dirty = true;
    if (!io.sound(true)) return lost("Sonos could not start.");
    waiting = Wait::Playback;
    deadline = io.now() + 25000;
}

void Session::arm() {
    countdown(io.now() + (view.streaming ? 2000 : 3000));
    Packet p;
    p.kind = Kind::Arm;
    p.data[0] = int32_t(start + offset);
    send(p);
}

void Session::pollRemote() {
    Remote state = io.remote();
    if (io.now() >= deadline) state = Remote::Failed;
    if (state == Remote::Pending) return;
    auto previous = waiting;
    waiting = Wait::None;
    if (previous == Wait::Pause) {
        view.busy = false;
        if (state != Remote::Ready) return lost("Pause not confirmed. Check the Sonos room.");
        view.status.clear();
        dirty = true;
    } else if (state != Remote::Ready) {
        lost(previous == Wait::Artwork ? "Could not prepare artwork." : "Sonos start not confirmed. Check speaker.");
    } else if (previous == Wait::Artwork) sharePrompt();
    else arm();
}

// The first probe follows the complete image on the same ordered connection.
// Keep the lowest-latency round trip to limit queueing error, and never use
// packet arrival order to determine who tapped first.
void Session::probe() {
    Packet p;
    p.kind = Kind::Probe;
    p.data[0] = samples;
    probeSent = io.now();
    send(p);
}

void Session::countdown(int64_t when) {
    start = when;
    armed = view.solo || view.guest;
    timedOut = false;
    view.scene = Scene::Countdown;
    view.status.clear();
    view.elapsedMs = int(io.now() - start);
    dirty = true;
}

void Session::results() {
    auto& v = view;
    bool stopping = io.sound(false);
    if (v.streaming) {
        v.busy = stopping;
        v.status = stopping ? "Pausing Sonos..." : "Check Sonos: pause not confirmed.";
        if (stopping) {
            waiting = Wait::Pause;
            deadline = io.now() + 15000;
        }
    }
    auto& r = deck[v.round];
    auto& s = songs[r.song];
    score(v, r.solution);
    v.credit = s.title + " / " + s.artist + " / " + std::to_string(s.year);
    dirty = true;
    Packet p;
    p.kind = Kind::Results;
    p.set(0, v.solution);
    p.set(1, v.credit);
    for (int i = 0; i < 2; ++i) {
        p.set(2 + i, v.answers[i].text);
        p.data[i] = v.answers[i].elapsedMs;
        p.data[2 + i] = v.answers[i].points;
        p.data[4 + i] = v.scores[i];
    }
    send(p);
}

void Session::receive(const Packet& p) {
    auto& v = view;
    if (v.scene == Scene::Lost) return;
    if (!p.valid()) return lost("Check both devices have matching firmware.");
    lastReceived = io.now();
    if (p.kind == Kind::Beat) return;
    auto d = p.data;
    if (v.guest && p.kind == Kind::Setup && p.serial > serial) {
        if (d[0] < 0 || d[0] > 2020 || d[1] < 0 || d[1] >= genreCount || d[2] < 0 || d[2] > 15)
            return lost("Invalid room settings.");
        serial = p.serial;
        v.scene = Scene::Setup;
        v.status.clear();
        v.config = {d[0], d[1], d[2]};
        v.available = d[3];
        v.demo = d[4];
        v.streaming = d[5];
        v.ready = false;
        v.scores[0] = v.scores[1] = 0;
        dirty = true;
        return;
    }
    if (v.guest && p.kind == Kind::Prepare && p.serial > serial) {
        if (d[0] < 0 || d[0] >= roundCount || d[1] < 0 || d[1] > 3 || d[2] < 1000 || d[2] > 30000)
            return lost("Invalid round.");
        clearRound(v);
        if (v.streaming) v.status = "Waiting for Sonos playback...";
        serial = p.serial;
        v.round = d[0];
        v.prompt.mode = Mode(d[1]);
        v.prompt.durationMs = d[2];
        v.prompt.question = p.fields[0];
        v.prompt.hint = p.fields[1];
        for (int i = 0; i < 4; ++i) v.prompt.choices[i] = p.fields[i + 2];
        dirty = true;
        return;
    }
    if (p.serial != serial) return;
    if (v.guest) {
        if (p.kind == Kind::Wait && (v.scene == Scene::Setup || v.scene == Scene::Results)) {
            clearRound(v);
            dirty = true;
        } else if (p.kind == Kind::Probe && v.scene == Scene::Loading) {
            Packet reply;
            reply.kind = Kind::Reply;
            reply.data[0] = d[0];
            reply.data[1] = int32_t(lastReceived);
            send(reply);
        } else if (p.kind == Kind::Arm && v.scene == Scene::Loading) {
            // Subtract in modulo-32-bit time to survive long device uptimes.
            int32_t lead = int32_t(uint32_t(d[0]) - uint32_t(lastReceived));
            if (lead < 500 || lead > 3500) return lost("Start missed. Rejoin to sync.");
            countdown(lastReceived + lead);
            Packet ack;
            ack.kind = Kind::Armed;
            send(ack);
        } else if (p.kind == Kind::Results && v.scene == Scene::Playing) {
            v.solution = p.fields[0];
            v.credit = p.fields[1];
            for (int i = 0; i < 2; ++i) {
                v.answers[i] = {p.fields[2 + i], d[i], d[2 + i]};
                v.scores[i] = d[4 + i];
            }
            v.scene = Scene::Results;
            v.status.clear();
            dirty = true;
        } else if (p.kind == Kind::Final && v.scene == Scene::Results) {
            v.scene = Scene::Final;
            dirty = true;
        }
        return;
    }
    if (p.kind == Kind::Ready && v.scene == Scene::Setup) {
        v.ready = d[0];
        dirty = true;
    } else if (p.kind == Kind::Reply && v.scene == Scene::Loading && waiting == Wait::None && d[0] == samples) {
        int64_t rtt = lastReceived - probeSent;
        if (rtt < bestRtt) {
            bestRtt = rtt;
            offset = int32_t(uint32_t(d[1]) - uint32_t(probeSent + rtt / 2));
        }
        if (++samples < 10) return probe();
        if (bestRtt > 80) return lost("Timing unstable. Move closer and rejoin.");
        clocksReady();
    } else if (p.kind == Kind::Armed && v.scene == Scene::Countdown) {
        armed = true;
    } else if (v.scene == Scene::Playing) {
        int64_t elapsed = lastReceived - start;
        if (p.kind == Kind::Answer && elapsed < v.prompt.durationMs + graceMs &&
            d[0] <= elapsed + 50 && d[0] >= elapsed - graceMs)
            answer(v, 1, p.fields[0], d[0]);
        if (p.kind == Kind::Timeout && elapsed >= v.prompt.durationMs - 50) timedOut = true;
    }
}

void Session::input(Event e, int64_t touchTime, uint32_t seed) {
    auto& v = view;
    if (v.scene == Scene::Setup) {
        if (v.guest) {
            if (e.action == Action::Ready) {
                v.ready = !v.ready;
                Packet p;
                p.kind = Kind::Ready;
                p.data[0] = v.ready;
                send(p);
                dirty = true;
            }
            return;
        }
        auto& c = v.config;
        if (v.streaming && (e.action == Action::Era || e.action == Action::Genre)) return;
        if (e.action == Action::Era) c.era = !c.era ? 1960 : c.era >= 2020 ? 0 : c.era + 10;
        else if (e.action == Action::Genre) c.genre = (c.genre + 1) % genreCount;
        else if (e.action == Action::ToggleMode && e.value >= 0 && e.value < 4) c.modes ^= 1 << e.value;
        else if (e.action == Action::Start && (v.solo || v.ready)) {
            if (generate(songs, c, seed, deck, v.status)) {
                v.round = 0;
                return prepare();
            }
            dirty = true;
            return;
        } else return;
        setup();
    } else if (v.scene == Scene::Playing) {
        int player = v.guest ? 1 : 0;
        if (v.answers[player].elapsedMs >= 0 || touchTime < start || touchTime >= start + v.prompt.durationMs)
            return;
        std::string text;
        if (v.prompt.mode == Mode::Keyboard) {
            if (e.action == Action::Key) {
                if (e.value == 8 && !v.typed.empty()) v.typed.pop_back();
                else if (v.typed.size() < 12 && ((e.value >= 'A' && e.value <= 'Z') || e.value == ' '))
                    v.typed += char(e.value);
                dirty = true;
                return;
            }
            if (e.action != Action::Submit) return;
            text = v.typed;
            text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
        } else if (e.action == Action::Pick && e.value >= 0 && e.value < 4) {
            text = v.prompt.choices[e.value];
        }
        int ms = int(touchTime - start);
        if (!answer(v, player, text, ms)) return;
        dirty = true;
        if (v.guest) {
            Packet p;
            p.kind = Kind::Answer;
            p.set(0, text);
            p.data[0] = ms;
            send(p);
        }
    } else if (!v.guest && !v.busy && v.scene == Scene::Results && e.action == Action::Next) {
        if (v.round + 1 < roundCount) {
            ++v.round;
            return prepare();
        }
        v.scene = Scene::Final;
        dirty = true;
        Packet p;
        p.kind = Kind::Final;
        send(p);
    } else if (!v.guest && v.scene == Scene::Final && e.action == Action::Again) setup();
}

void Session::tick() {
    auto& v = view;
    auto now = io.now();
    if (v.scene == Scene::Lost || v.scene == Scene::Home) return;
    if (!v.solo) {
        if (now - lastReceived > 8000) return lost("Connection timed out. Rejoin to play.");
        if (now - lastSent >= 1000) {
            Packet beat;
            send(beat);
        }
    }
    if (waiting != Wait::None && v.scene != Scene::Lost) {
        pollRemote();
        return;
    }
    if (v.scene != Scene::Countdown && v.scene != Scene::Playing) return;
    v.elapsedMs = int(now - start);
    if (v.scene == Scene::Countdown) {
        if (!armed && v.elapsedMs >= -250) return lost("Missing start confirmation.");
        if (v.elapsedMs < 0) return;
        if (v.elapsedMs > 100) return lost("Start missed. Rejoin to sync.");
        v.scene = Scene::Playing;
        if (!v.guest && !v.streaming && !io.sound(true)) return lost("Audio did not start. Round cancelled.");
        dirty = true;
    }
    bool end = v.elapsedMs >= v.prompt.durationMs;
    bool hostDone = v.answers[0].elapsedMs >= 0 || end;
    bool guestDone = v.answers[1].elapsedMs >= 0 || timedOut;
    if (v.guest) {
        if (end && !guestDone) {
            timedOut = true;
            Packet p;
            p.kind = Kind::Timeout;
            send(p);
        }
    } else if (hostDone && (v.solo || guestDone)) results();
    else if (!v.solo && v.elapsedMs >= v.prompt.durationMs + graceMs)
        lost("Answer not confirmed. Round cancelled.");
}

} // namespace game
