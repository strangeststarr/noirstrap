#pragma once
#include <filesystem>
#include <string>

// Backup & restore: one .json file with your settings (profiles, crosshair, filters...), game
// history and favorites, and your own cursors and fonts. Nothing else (no Roblox files, no clips).
// A restore is staged and applied by the next start, after this process has quit, so nothing
// running can write the old settings back over it.
namespace backup {

bool Export(const std::filesystem::path& file, std::string& err);
bool Stage(const std::filesystem::path& file, std::string& err);   // checks it, then copies it to restore.pending
void ApplyPending();                                                // startup, before settings load

}
