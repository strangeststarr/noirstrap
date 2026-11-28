#pragma once

// Always-on-top stats panel drawn over the Roblox window: drag it anywhere (it never takes
// focus from the game) or lock it to make it click-through.
// It's a separate desktop window (no injection), so it works with Hyperion.
namespace overlay {

void Start();
void Stop();
void Toggle();          // hotkey: Ctrl+Shift+O
bool Shown();           // user toggle state

}
