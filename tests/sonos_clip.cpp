#include "../src/clip_identity.h"

#include <cassert>

using namespace sonos::clip_identity;

int main() {
    const char* id = "4uLU6hMCjMI75M1A2tKUQC";
    const char* uri = "x-sonos-spotify:spotify%3atrack%3a4uLU6hMCjMI75M1A2tKUQC?sid=9&flags=8232&sn=1";
    assert(matches(17, id, "17", uri));
    assert(matches(17, id, "17", "spotify%3Atrack%3A4uLU6hMCjMI75M1A2tKUQC"));
    assert(matches(17, id, "17", "spotify:track:4uLU6hMCjMI75M1A2tKUQC"));
    assert(matches(17, id, "17", "x-sonos-http:spotify%253atrack%253A4uLU6hMCjMI75M1A2tKUQC?sid=9"));

    // The same song may already be playing from an older queue entry.
    assert(!matches(17, id, "16", uri));
    assert(!matches(17, id, "17x", uri));
    assert(!matches(17, id, "", uri));
    assert(!matches(0, id, "0", uri));
    assert(!matches(17, id, "17", "spotify:track:4uLU6hMCjMI75M1A2tKUQc"));
    assert(!matches(17, id, "17", "spotify:track:4uLU6hMCjMI75M1A2tKUQCx"));
    assert(!matches(17, id, "17", "spotify:album:4uLU6hMCjMI75M1A2tKUQC"));
    assert(!matches(17, id, "17", "spotify:track:other?next=spotify:track:4uLU6hMCjMI75M1A2tKUQC"));
    assert(!matches(17, id, "17", "http://example.com/spotify:track:4uLU6hMCjMI75M1A2tKUQC"));
    assert(!matches(17, id, "17", nullptr));
    assert(!matches(17, nullptr, "17", uri));
    assert(!spotifyTrack("spotify:track:short", "short"));
    assert(!queueNumber(nullptr));
    assert(!queueNumber("-1"));
    assert(!queueNumber("4294967297"));
    assert(queueNumber("4294967295") == UINT32_MAX);
}
