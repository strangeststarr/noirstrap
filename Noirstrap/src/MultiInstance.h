#pragma once

// Roblox enforces one client per machine with a named kernel object. If something else
// owns that object before the first client starts, every client believes it is not
// the first one to check and all of them keep running.
namespace multi {

bool Enable();     // returns false if a Roblox client already owns the singleton
void Disable();
bool Active();
void Reacquire();  // call once no Roblox client is running: take ownership of the lock

}
