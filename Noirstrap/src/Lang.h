#pragma once
#include <string>

// UI language (English / Spanish) and the time-of-day greeting.
// T() takes the English text and returns the Spanish one when Spanish is on and a
// translation exists, otherwise the English text unchanged.
namespace lang {

enum Id { EN = 0, ES = 1 };
void Set(int id);
int  Get();
inline bool Es() { return Get() == ES; }

const char* T(const char* en);
std::string T(const std::string& en);   // also handles a few "Prefix + value" messages

void Audit(bool on);                    // log every string with no Spanish version (once each)

// "Good evening, Hails" (or just "Good evening" without a nickname) and a short friendly line.
// The line is picked once per part of the day, so it doesn't change every frame.
std::string Greeting(const std::string& nickname);
std::string GreetingLine();

}
