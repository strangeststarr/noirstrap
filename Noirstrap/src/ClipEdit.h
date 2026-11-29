#pragma once
#include <string>
#include <filesystem>
#include <d3d11.h>

// The clip editor on the Replay page: plays a saved clip inside Noirstrap (Media Foundation's
// media engine, picture and sound), and writes a trimmed copy, either at the clip's own quality
// or squeezed under Discord's 10 MB upload limit. The original clip is never changed.
namespace clipedit {

bool Open(const std::filesystem::path& clip);
void Close();
bool IsOpen();
std::filesystem::path Path();
std::string Error();                 // couldn't open / play (empty = fine)

bool Ready();                        // length and size are known
double Duration();                   // seconds
double Time();
bool Playing();
void Play();
void Pause();
void Seek(double sec);
void SetMuted(bool m);
bool Muted();

// The current picture, refreshed when the clip moves on. nullptr until the first frame.
ID3D11ShaderResourceView* Frame(int& w, int& h);

// Writes [in, out] to a new .mp4 next to the clip, in the background.
void Export(double in, double out, bool discord);
struct ExportState { bool busy = false; float progress = 0; std::string error; std::filesystem::path out; };
ExportState GetExport();
void ClearExport();

// Puts the file on the clipboard the way Explorer does, so Ctrl+V in Discord attaches it.
bool CopyToClipboard(const std::filesystem::path& p);

void TestExport(const std::filesystem::path& src, double in, double out, bool discord);

}
