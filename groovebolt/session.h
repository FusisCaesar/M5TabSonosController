#pragma once

#include "game.h"

namespace game {

// One TCP connection per match pair. Both devices run the same firmware and
// exchange fixed-size little-endian records, never pointers or std::strings.
enum class Kind : int32_t { Setup, Ready, Prepare, Probe, Reply, Arm, Armed, Answer, Timeout, Results, Final, Beat };

struct Packet {
    static constexpr uint32_t protocol = 0x47420101;
    uint32_t version = protocol;
    Kind kind = Kind::Beat;
    int32_t serial = 0;
    int32_t data[8] = {};
    char fields[6][80] = {};

    bool valid() const;
    void set(int index, const std::string& text);
};
static_assert(sizeof(Packet) == 524, "Incompatible game protocol layout");
constexpr size_t artBytes = artSize * artSize * sizeof(uint16_t);

class Device {
public:
    virtual int64_t now() = 0; // monotonic milliseconds on this device
    virtual bool send(const Packet& packet, const uint16_t* art) = 0;
    virtual bool load(const Song& song, Mode mode, uint16_t* art) = 0;
    virtual bool sound(bool play) = 0;
};

class Session {
public:
    explicit Session(Device& device) : io(device) {}
    View view;
    std::vector<Song> songs;
    bool dirty = true;
    void connected(bool guest, bool solo, uint16_t* artBuffer);
    void lost(const std::string& message);
    void receive(const Packet& p);
    void input(Event e, int64_t touchTime, uint32_t seed);
    void tick();

private:
    Device& io;
    Round deck[roundCount];
    uint16_t* pixels = nullptr;
    int32_t serial = 0;
    int64_t start = 0, lastReceived = 0, lastSent = 0;
    bool armed = false, timedOut = false;
    int samples = 0;
    int64_t probeSent = 0, bestRtt = 0, offset = 0;

    void send(Packet& p);
    void setup();
    void prepare();
    void probe();
    void countdown(int64_t when);
    void results();
};

} // namespace game
