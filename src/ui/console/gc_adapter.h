/*
    Copyright 2026 PiersonMD

    This file is part of Maelle.

    Maelle is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
    version.

    Maelle is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
    details.

    You should have received a copy of the GNU General Public License along with Maelle. If not, see
    <https://www.gnu.org/licenses/>.
*/

// GameCube controllers in a USB adapter (Nintendo's, or another in its Wii U mode), from the gc-gba-link-wiiu project:
// each port's buttons as the GamePad's, so key binds and menus work with them; port N is always player N

#pragma once

#include <cstdint>

namespace GcAdapter {
    const int PORTS = 4;

    void start();
    void stop();
    void update(); // Once a frame: starts the adapter reading again if it stopped, as after the HOME menu

    // A port's GamePad buttons and whether a controller is plugged into it; Start and Z held together are HOME, since a
    // GameCube controller has no HOME button
    uint32_t buttons(int port, bool &connected);
}
