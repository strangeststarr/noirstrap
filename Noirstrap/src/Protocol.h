#pragma once
#include <string>

namespace protocol {

bool IsDefault();                // roblox-player: points at this exe
bool Register(std::string& err); // backs up the previous handler into config first
bool Restore(std::string& err);  // puts the previous handler back
void Unregister();               // uninstall: restore the previous handler, or remove ours
std::string PreviousHandlerName();
bool PreviousHandlerInstalled();  // the recorded launcher's exe still exists
void ForgetPrevious();            // drop the record (it was uninstalled), which hides "Switch back"
std::string CurrentHandlerName(); // "Fishstrap", "Bloxstrap", "Roblox's own launcher", "nothing"...

// Fresh PC (no handler, or the handler's exe is gone) or an old copy of Noirstrap at another
// path: register this exe so "Play" on roblox.com works. Never takes over a working launcher.
void AutoRegisterIfNeeded();

}
