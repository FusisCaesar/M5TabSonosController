#pragma once

#include "game.h"

namespace screen {

bool begin();
void draw(const game::View& view);
game::Event tap(int x, int y);

}  // namespace screen
