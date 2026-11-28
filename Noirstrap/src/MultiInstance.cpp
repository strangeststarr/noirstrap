#include "MultiInstance.h"
#include "Util.h"

namespace multi {

static HANDLE g_mutex = nullptr;
static HANDLE g_event = nullptr;

bool Enable() {
    if (g_mutex) return true;
    g_mutex = CreateMutexW(nullptr, TRUE, L"ROBLOX_singletonMutex");
    bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
    // Newer clients also probe a singleton event; hold that too.
    g_event = CreateEventW(nullptr, TRUE, FALSE, L"ROBLOX_singletonEvent");
    if (existed) {
        util::Log("multi-instance: singleton already owned by a running client");
        // We still have a handle; once that client exits we stay the owner.
        WaitForSingleObject(g_mutex, 0);
    }
    util::Log("multi-instance enabled (mutex=%p event=%p existed=%d)", g_mutex, g_event, existed);
    return !existed;
}

void Disable() {
    if (g_mutex) { ReleaseMutex(g_mutex); CloseHandle(g_mutex); g_mutex = nullptr; }
    if (g_event) { CloseHandle(g_event); g_event = nullptr; }
}

bool Active() { return g_mutex != nullptr; }

}

namespace multi {
void Reacquire() {
    if (!g_mutex) return;
    DWORD r = WaitForSingleObject(g_mutex, 0); // WAIT_ABANDONED also grants ownership
    util::Log("multi-instance: reacquire -> %lu", r);
}
}
