#pragma once
#include <functional>

// Runs a raygui screen on a fixed 1920x1080 canvas that is scaled to the window. Esc does not
// close the game while it runs.
//   frame    : draws one frame, returns true when the screen is finished
//   mayClose : asked when the player closes the window
// Returns false when the window was closed.
bool runScreen(const std::function<bool(float dt)>& frame, const std::function<bool()>& mayClose);
