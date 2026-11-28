#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <filesystem>

// Instant replay: while a Roblox window is open, its picture (Windows Graphics Capture, the
// same API the Snipping Tool uses: only that window, never the rest of the screen) and its sound
// are encoded on the GPU into a rolling buffer kept in memory. The hotkey writes the last N
// seconds to an .mp4. Nothing is saved or uploaded unless you press it.
namespace replay {

void Start();
void Stop();
void Update();                       // main thread, a few times a second: follow settings + clients

enum class State { Off, Waiting, Recording, Error };
State GetState();
std::string Describe();              // one-line status for the settings page
double Buffered();                   // seconds currently held
std::string Encoder();               // "NVIDIA NVENC H.264 Encoder MFT"...

void Save();                         // hotkey: write the clip (runs in the background)
std::filesystem::path Folder();

struct Clip { std::filesystem::path path; std::string name; uint64_t bytes = 0; int64_t when = 0; };
std::vector<Clip> Clips();           // newest first

const char* KeyName(int idx);

// --replay-test <seconds> <mp4>: record the foreground Roblox window (or the desktop window
// if there's none) for N seconds and save it, logging every step.
void SelfTest(double seconds, const std::wstring& out);

}
