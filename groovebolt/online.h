#pragma once

#include "session.h"

namespace online {

void begin();
bool provision(game::View& home);
void input(game::View& source, game::Action action);
game::Action poll(game::View& source, std::vector<game::Song>& songs);

bool prepare(const game::Song& song, game::Mode mode, uint16_t* art);
bool sound(bool play);
game::Remote progress();
// Keep the LAN alive until a late start or pending pause has been dealt with.
bool close();

} // namespace online
