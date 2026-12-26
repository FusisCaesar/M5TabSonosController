#pragma once

#include "game.h"

namespace media {

// After M5.begin(), before networking or other I2C users.
bool begin();

// Host/solo only. False selects the built-in demo catalog.
bool library(std::vector<game::Song>& songs);

// Load before countdown. art holds artSize * artSize native RGB565 pixels.
bool prepare(const game::Song& song, game::Mode mode, uint16_t* art);
// An absent or unsupported remote image uses the same illustrated fallback as SD.
bool remoteArt(const game::Song& song, game::Mode mode, uint16_t* art, const uint8_t* jpg, size_t length);
bool play();
void stop();
void loop();

} // namespace media
