#pragma once

#include "game.h"

namespace media {

// After M5.begin(), before networking or other I2C users.
bool begin();

// Host/solo only. False selects the built-in demo catalog.
bool library(std::vector<game::Song>& songs);

// Load before countdown. art holds artSize * artSize native RGB565 pixels.
bool prepare(const game::Song& song, game::Mode mode, uint16_t* art);
bool play();
void stop();
void loop();

} // namespace media
