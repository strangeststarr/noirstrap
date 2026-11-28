// Release notes shown on the "What's new" screen (included by UI.cpp).
// Newest first, short and to the point. Each line in English and Spanish; tag: 0 new, 1 better, 2 fix.

struct ChangeLine { int tag; const char* en; const char* es; };
struct Release { const char* ver; int y, m, d; const char* nameEn; const char* nameEs; const ChangeLine* lines; int count; };

static const ChangeLine kV252[] = {
    { 1, "Bigger icon on the taskbar, Start and the desktop.", "Icono más grande en la barra de tareas, Inicio y el escritorio." },
    { 2, "After an update, desktop and Start shortcuts show the new icon right away.", "Tras actualizar, los accesos directos del escritorio e Inicio muestran el nuevo icono al momento." },
};
static const ChangeLine kV251[] = {
    { 0, "New icon: four Roblox-style blocks in white neon. The app's logo matches it.", "Nuevo icono: cuatro bloques estilo Roblox en neón blanco. El logo de la app también." },
};
static const ChangeLine kV250[] = {
    { 0, "Speedrun timer: a big timer to the millisecond in the top-left of Roblox.", "Cronómetro speedrun: un temporizador grande al milisegundo arriba a la izquierda de Roblox." },
    { 0, "One key does it all: F1 starts, pauses, then resets. Alt + T hides it.", "Una sola tecla: F1 inicia, pausa y luego reinicia. Alt + T lo oculta." },
};
static const ChangeLine kV240[] = {
    { 0, "6 new animation sets: Decrypt, CRT, Breach, Mainframe, Corrupted, Synthwave.", "6 sets de animación nuevos: Descifrar, CRT, Brecha, Mainframe, Corrupto, Synthwave." },
    { 0, "New intros: Void, Decrypt, CRT, Breach. New entrances: Emerge, Step, Flicker, Shift.", "Intros nuevas: Vacío, Descifrar, CRT, Brecha. Entradas nuevas: Emerger, Pasos, Parpadeo, Salto." },
    { 0, "New backgrounds: Code rain, Static, Wireframe.", "Fondos nuevos: Lluvia de código, Estática, Malla." },
    { 1, "Void has its own intro and entrance: a slit of light opening in pure black.", "Vacío tiene su propia intro y entrada: una rendija de luz que se abre en negro puro." },
    { 2, "Intros always play from the start, even when Noirstrap takes a moment to open.", "Las intros siempre se ven desde el principio, aunque Noirstrap tarde en abrir." },
    { 2, "The start menu always comes in cleanly, even with glitchy animation sets.", "El menú de inicio siempre entra limpio, incluso con los sets de animación glitch." },
};
static const ChangeLine kV230[] = {
    { 0, "Noir is now ultra black. The previous look is still there as Old Noir.", "Noir ahora es ultra negro. El estilo anterior sigue disponible como Noir clásico." },
    { 0, "Animation sets: Cinematic, Void, Glitch, Terminal, Heartbeat, Stardust, Aurora, Snappy.", "Sets de animación: Cinemática, Vacío, Glitch, Terminal, Latido, Polvo estelar, Aurora, Rápido." },
    { 0, "Mix your own: intro, entrances, background and speed. In Themes.", "Crea tu mezcla: intro, entradas, fondo y velocidad. En Temas." },
};
static const ChangeLine kV220[] = {
    { 0, "Themes: 11 presets, from black and white to light mode and colour.", "Temas: 11 predefinidos, desde blanco y negro hasta modo claro y color." },
    { 0, "Make your own themes: pick the colours, tune the contrast.", "Crea tus propios temas: elige los colores y ajusta el contraste." },
    { 1, "Anti-AFK never switches windows while you're busy. It waits until you're still, and hands back if you move the mouse.", "El anti-AFK nunca cambia de ventana mientras estás ocupado. Espera a que estés quieto y te devuelve si mueves el ratón." },
};
static const ChangeLine kV210[] = {
    { 0, "Anti-AFK: in-game panel (Alt + A). Walk in circles or W + S, even while you use other apps. Alt + A again stops it. Turn it on in Overlay.", "Anti-AFK: panel en el juego (Alt + A). Camina en círculos o W + S, incluso mientras usas otras apps. Alt + A otra vez lo para. Actívalo en Overlay." },
    { 0, "Search everything with Ctrl + K.", "Busca lo que sea con Ctrl + K." },
    { 0, "Arrange windows: grid, side by side, or main + side.", "Ordenar ventanas: cuadrícula, lado a lado o principal + lateral." },
    { 0, "Desktop shortcuts for your games, and a Play menu in the tray.", "Accesos directos de tus juegos en el escritorio, y un menú Jugar en la bandeja." },
    { 0, "Crash card with one-click rejoin.", "Tarjeta de crasheo para volver con un clic." },
    { 0, "Discord: optional Join server button.", "Discord: botón opcional para unirse al servidor." },
    { 0, "Backup and restore your setup.", "Copia de seguridad y restauración de tu configuración." },
    { 1, "Safety: official download notice and a file fingerprint in About.", "Seguridad: aviso de descarga oficial y huella del archivo en Acerca de." },
    { 1, "Smooth screen transitions and a new launch screen.", "Transiciones suaves entre pantallas y nueva pantalla al abrir Roblox." },
    { 2, "Game list buttons work again. One Profile button per game.", "Los botones de la lista de juegos vuelven a funcionar. Un botón Perfil por juego." },
};
static const ChangeLine kV200[] = {
    { 0, "Self-updating exe with an update screen.", "El exe se actualiza solo, con pantalla de actualización." },
    { 0, "What's new screen.", "Pantalla de novedades." },
    { 1, "New intro, smooth scrolling, buttons that fit their text.", "Nueva intro, desplazamiento suave, botones que caben con su texto." },
};
static const ChangeLine kV190[] = {
    { 0, "Games page: history, favorites, per-game profiles.", "Página Juegos: historial, favoritos, perfiles por juego." },
    { 0, "Server card, auto-reconnect, instant replay.", "Tarjeta del servidor, reconexión automática, repetición instantánea." },
    { 0, "Instance manager, crosshair, Mods, Spotify.", "Gestor de instancias, mira, Mods, Spotify." },
};
static const ChangeLine kV180[] = {
    { 0, "Spanish, welcome setup, launch intro.", "Español, bienvenida, intro al abrir." },
};
static const ChangeLine kV170[] = {
    { 0, "Mini music player.", "Mini reproductor de música." },
};
static const ChangeLine kV160[] = {
    { 0, "Music Link for YouTube Music.", "Music Link para YouTube Music." },
};
static const ChangeLine kV150[] = {
    { 0, "Music panel (Alt + M), draggable panels.", "Panel de música (Alt + M), paneles movibles." },
};
static const ChangeLine kV140[] = {
    { 0, "Discord presence.", "Presencia en Discord." },
};
static const ChangeLine kV130[] = {
    { 0, "Installs itself, clean uninstall.", "Se instala solo, desinstalación limpia." },
};
static const ChangeLine kV120[] = {
    { 1, "Cleaner start menu.", "Menú de inicio más limpio." },
};
static const ChangeLine kV110[] = {
    { 0, "Screen filters, start menu, background Roblox updates.", "Filtros de pantalla, menú de inicio, Roblox se actualiza en segundo plano." },
};
static const ChangeLine kV100[] = {
    { 0, "First release: multi-instance, FPS unlock, tweaks, overlay.", "Primera versión: multi-instancia, FPS sin límite, ajustes, overlay." },
};

#define NS_REL(v, y, m, d, en, es, arr) { v, y, m, d, en, es, arr, (int)(sizeof arr / sizeof arr[0]) }
static const Release kReleases[] = {
    NS_REL("2.5.2", 2026, 11, 28, "Neon", "Neón", kV252),
    NS_REL("2.5.1", 2026, 11, 28, "Neon", "Neón", kV251),
    NS_REL("2.5.0", 2026, 11, 28, "Split", "Split", kV250),
    NS_REL("2.4.0", 2026, 11, 28, "Signal", "Señal", kV240),
    NS_REL("2.3.0", 2026, 11, 28, "Noir & Motion", "Noir y movimiento", kV230),
    NS_REL("2.2.0", 2026, 11, 28, "Themes", "Temas", kV220),
    NS_REL("2.1.0", 2026, 11, 27, "Power Tools", "Herramientas avanzadas", kV210),
    NS_REL("2.0.0", 2026, 11, 27, "The premium update", "La actualización premium", kV200),
    NS_REL("1.9.0", 2026, 11, 27, "Game night", "Noche de juegos", kV190),
    NS_REL("1.8.0", 2026, 11, 26, "Hola", "Hola", kV180),
    NS_REL("1.7.0", 2026, 11, 26, "Mini player", "Mini reproductor", kV170),
    NS_REL("1.6.0", 2026, 11, 26, "Music Link", "Music Link", kV160),
    NS_REL("1.5.0", 2026, 11, 26, "Music", "Música", kV150),
    NS_REL("1.4.0", 2026, 11, 26, "Discord", "Discord", kV140),
    NS_REL("1.3.0", 2026, 11, 26, "Installs itself", "Se instala solo", kV130),
    NS_REL("1.2.0", 2026, 11, 26, "Start menu", "Menú de inicio", kV120),
    NS_REL("1.1.0", 2026, 11, 26, "Filters", "Filtros", kV110),
    NS_REL("1.0.0", 2026, 11, 26, "First light", "Primera luz", kV100),
};
#undef NS_REL
static const int kReleaseCount = (int)(sizeof kReleases / sizeof kReleases[0]);
