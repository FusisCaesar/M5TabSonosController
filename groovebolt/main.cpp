#include "board.h"
#include "media.h"
#include "screen.h"
#include "session.h"

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

SET_LOOP_TASK_STACK_SIZE(24 * 1024);

namespace {
using namespace game;

constexpr char ssid[] = "Groovebolt";
constexpr uint16_t port = 4812;
WiFiServer server(port, 1);
WiFiClient peer;
uint16_t* pixels = nullptr;
bool audioOk = false;

class Tablet : public Device {
public:
    int64_t now() override { return board::nowUs() / 1000; }

    bool send(const Packet& p, const uint16_t* art) override {
        if (peer.write(reinterpret_cast<const uint8_t*>(&p), sizeof(p)) != sizeof(p)) return false;
        return !art || peer.write(reinterpret_cast<const uint8_t*>(art), artBytes) == artBytes;
    }

    bool load(const Song& song, Mode mode, uint16_t* art) override {
        return media::prepare(song, mode, art);
    }

    bool sound(bool play) override {
        if (play) return media::play();
        media::stop();
        return true;
    }
};

Tablet tablet;
Session session(tablet);
View& view = session.view;
bool linked = false;
int64_t joiningSince = 0, lastConnect = 0;
Packet incoming;
size_t received = 0;

void disconnect() {
    linked = false;
    peer.stop();
    server.end();
    WiFi.mode(WIFI_OFF);
    received = 0;
}

void start(Action role) {
    if (role != Action::Join && !audioOk) return session.lost("Speaker unavailable. Restart the host.");
    view.guest = role == Action::Join;
    view.scene = Scene::Connecting;
    view.status = view.guest ? "Joining Ember..." : "Reading music library...";
    screen::draw(view);
    if (!view.guest) media::library(session.songs);
    if (role == Action::Solo) return session.connected(false, true, pixels);

    WiFi.persistent(false);
    if (view.guest) {
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);
        WiFi.begin(ssid, view.typed.c_str());
        view.typed.clear();
        joiningSince = tablet.now();
    } else {
        WiFi.mode(WIFI_AP);
        auto code = std::to_string(10000000 + esp_random() % 90000000);
        if (!WiFi.softAP(ssid, code.c_str(), 1, 0, 1)) return session.lost("Cannot create Wi-Fi room.");
        server.begin();
        view.status = "On Tide tap Join, then enter " + code;
    }
    session.dirty = true;
}

void connectPeer() {
    if (view.guest) {
        auto now = tablet.now();
        if (now - joiningSince > 25000) return session.lost("Check the room code and try again.");
        if (WiFi.status() != WL_CONNECTED || now - lastConnect < 750) return;
        lastConnect = now;
        if (!peer.connect(WiFi.gatewayIP(), port, 350)) return;
    } else {
        peer = server.accept();
        if (!peer) return;
    }
    peer.setNoDelay(true);
    linked = true;
    session.connected(view.guest, false, pixels);
}

// TCP may split a frame anywhere. Only the guest accepts artwork, and only
// after a complete, version-checked header. Never wait here for missing data.
void receive() {
    for (int i = 0; i < 8 && peer.available(); ++i) {
        bool art = received >= sizeof(Packet);
        auto* dst = art ? reinterpret_cast<uint8_t*>(pixels) : reinterpret_cast<uint8_t*>(&incoming);
        size_t offset = art ? received - sizeof(Packet) : received;
        size_t left = (art ? artBytes : sizeof(Packet)) - offset;
        int count = peer.read(dst + offset, left);
        if (count <= 0) break;
        received += count;
        if (size_t(count) < left) continue;
        if (!art) {
            if (!incoming.valid()) return session.lost("Update both tablets to the same firmware.");
            if (incoming.kind == Kind::Prepare) {
                if (!view.guest) return session.lost("Unexpected round from guest.");
                continue;
            }
        }
        received = 0;
        session.receive(incoming);
        if (view.scene == Scene::Lost) return;
    }
    if (!peer.connected()) session.lost("Other tablet left. Start a new room.");
}

void handle(Event e, int64_t at) {
    if (e.action == Action::None) return;
    if (e.action == Action::Back) {
        media::stop();
        disconnect();
        view = {};
        session.dirty = true;
    } else if (view.scene == Scene::Home) {
        if (e.action == Action::Join) {
            view.scene = Scene::Pair;
            view.guest = true;
            session.dirty = true;
        } else start(e.action);
    } else if (view.scene == Scene::Pair) {
        if (e.action == Action::Key) {
            if (e.value == 8 && !view.typed.empty()) view.typed.pop_back();
            if (e.value >= '0' && e.value <= '9' && view.typed.size() < 8) view.typed += char(e.value);
            session.dirty = true;
        } else if (e.action == Action::Join && view.typed.size() == 8) start(Action::Join);
    } else {
        session.input(e, at, e.action == Action::Start ? esp_random() : 0);
    }
}

} // namespace

void setup() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    M5.begin(cfg);
    board::begin();
    pixels = static_cast<uint16_t*>(heap_caps_malloc(artBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!screen::begin() || !pixels) {
        M5.Display.fillScreen(TFT_BLACK);
        M5.Display.drawString("Groovebolt: display memory unavailable", 40, 40);
        while (true) delay(1000);
    }
    audioOk = media::begin();
    if (!audioOk) view.status = "No speaker found. Join as guest.";
}

void loop() {
    media::loop();
    {
        board::I2CLock lock;
        M5.update();
    }
    auto t = M5.Touch.getDetail();
    if (t.wasPressed()) {
        auto at = tablet.now();
        handle(screen::tap(t.x, t.y), at);
    }
    if (!linked && view.scene == Scene::Connecting) connectPeer();
    if (linked || view.solo) {
        session.tick();
        if (linked && view.scene != Scene::Lost) receive();
    }
    if (view.scene == Scene::Lost && session.dirty) disconnect();

    // Only redraw countdown digits, whole seconds, reveal steps and input
    // changes. Poll the touch controller between frames on both devices.
    static int lastSecond;
    if (view.scene == Scene::Playing || view.scene == Scene::Countdown) {
        int second = view.elapsedMs < 0 ? (view.elapsedMs - 999) / 1000 : view.elapsedMs / 1000;
        if (second != lastSecond) session.dirty = true;
        lastSecond = second;
    }
    if (session.dirty) {
        screen::draw(view);
        session.dirty = false;
    }
    delay(2);
}
