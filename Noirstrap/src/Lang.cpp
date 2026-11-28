#include "Lang.h"
#include "Util.h"
#include <atomic>
#include <cstring>
#include <ctime>
#include <mutex>
#include <random>
#include <set>
#include <string_view>
#include <unordered_map>

namespace lang {

static std::atomic<int> g_lang{EN};
static std::atomic<bool> g_audit{false};

void Set(int id) { g_lang = id == ES ? ES : EN; }
int Get() { return g_lang; }
void Audit(bool on) { g_audit = on; }

#include "LangEs.inl"   // kEs: English -> Spanish

static const std::unordered_map<std::string_view, const char*>& Table() {
    static const std::unordered_map<std::string_view, const char*> t = [] {
        std::unordered_map<std::string_view, const char*> m;
        for (auto& [en, es] : kEs) m.emplace(en, es);
        return m;
    }();
    return t;
}

static void Miss(const char* en) {
    if (!g_audit || !en || !*en) return;
    static std::mutex mx;
    static std::set<std::string> seen;
    std::lock_guard lk(mx);
    if (seen.insert(en).second) util::Log("lang-miss: %s", en);
}

const char* T(const char* en) {
    if (!en || g_lang != ES) return en;
    auto& t = Table();
    auto it = t.find(en);
    if (it != t.end()) return it->second;
    Miss(en);
    return en;
}

std::string T(const std::string& en) {
    if (g_lang != ES) return en;
    auto& t = Table();
    auto it = t.find(en);
    if (it != t.end()) return it->second;
    for (auto& [pre, es] : kEsPrefix)
        if (en.size() > strlen(pre) && en.compare(0, strlen(pre), pre) == 0) return std::string(es) + en.substr(strlen(pre));
    Miss(en.c_str());
    return en;
}

// ------------------------------------------------------------------ greeting
static int Part(int h) {   // 0 morning, 1 afternoon, 2 evening, 3 night, 4 late night
    if (h >= 5 && h < 12) return 0;
    if (h >= 12 && h < 18) return 1;
    if (h >= 18 && h < 22) return 2;
    if (h >= 22) return 3;
    return 4;
}

static int Hour() { time_t t = time(nullptr); tm lt; localtime_s(&lt, &t); return lt.tm_hour; }

std::string Greeting(const std::string& nick) {
    static const char* en[] = { "Good morning", "Good afternoon", "Good evening", "Good night", "Still up" };
    static const char* es[] = { "Buenos días", "Buenas tardes", "Buenas noches", "Buenas noches", "¿Sigues despierto" };
    int p = Part(Hour());
    std::string g = (Es() ? es : en)[p];
    if (!nick.empty()) g += ", " + nick;
    if (p == 4) g += "?";
    return g;
}

std::string GreetingLine() {
    static const char* en[5][4] = {
        { "New day, new servers.", "Coffee first, then Roblox.", "Early start today.", "Hope you slept well." },
        { "Good time for a quick session.", "Your alts are waiting.", "What are we playing today?", "One game turns into five, right?" },
        { "Good time to play.", "Your friends are probably online.", "A few rounds to wind down.", "Servers are busy tonight." },
        { "Late session tonight?", "One more game, then bed. Maybe.", "Don't stay up too late.", "Servers are quieter this late." },
        { "It's late. One more?", "Sleep can wait, apparently.", "Everyone else is asleep.", "Take a break soon." },
    };
    static const char* es[5][4] = {
        { "Día nuevo, servidores nuevos.", "Primero café, luego Roblox.", "Hoy empiezas temprano.", "Espero que hayas dormido bien." },
        { "Buen momento para una partida rápida.", "Tus alts te esperan.", "¿A qué jugamos hoy?", "Una partida y terminan siendo cinco, ¿no?" },
        { "Buen momento para jugar.", "Seguro que tus amigos ya están conectados.", "Unas rondas para relajarte.", "Los servidores están llenos esta noche." },
        { "¿Sesión de noche?", "Una partida más y a dormir. Quizá.", "No te acuestes muy tarde.", "A estas horas los servidores están más tranquilos." },
        { "Es tarde. ¿Una más?", "Parece que el sueño puede esperar.", "Todos los demás ya duermen.", "Tómate un descanso pronto." },
    };
    // one line per part of the day, picked at random the first time that part comes up
    static int pickedFor = -1, pick = 0;
    int p = Part(Hour());
    if (p != pickedFor) {
        pickedFor = p;
        pick = (int)(std::random_device{}() % 4);
    }
    return (Es() ? es : en)[p][pick];
}

}
