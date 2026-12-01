// Release notes shown on the "What's new" screen (included by UI.cpp).
// Newest first, short and to the point. Each line in English and Spanish; tag: 0 new, 1 better, 2 fix.

struct ChangeLine { int tag; const char* en; const char* es; };
struct Release { const char* ver; int y, m, d; const char* nameEn; const char* nameEs; const ChangeLine* lines; int count; };

static const ChangeLine kV255[] = {
    { 0, "First update delivered by Noirstrap's own updater. Nothing else changed.", "Primera actualización instalada por el propio actualizador de Noirstrap. No cambia nada más." },
};
static const ChangeLine kV254[] = {
    { 0, "Noirstrap updates itself now. New versions come from GitHub, are checked against GitHub's fingerprint, and install while Roblox is closed. Settings > About.", "Noirstrap se actualiza solo. Las versiones nuevas vienen de GitHub, se comprueban con la huella de GitHub y se instalan con Roblox cerrado. Ajustes > Acerca de." },
    { 2, "Alt + R only closes your old client once the new one is in the server, so a full server no longer costs you your spot.", "Alt + R solo cierra tu cliente viejo cuando el nuevo ya está en el servidor, así que un servidor lleno ya no te quita el sitio." },
    { 0, "Harder to break when Roblox updates: new Roblox packages are placed by their name, the install is checked before it's used, and the game is read from Roblox's logs in several ways. If it still can't tell which game you're in, it says so.", "Más difícil de romper cuando Roblox se actualiza: los paquetes nuevos se colocan por su nombre, la instalación se comprueba antes de usarla y el juego se lee de los registros de Roblox de varias formas. Si aun así no sabe en qué juego estás, te avisa." },
    { 2, "Settings saved at the same moment from two places can't corrupt each other any more.", "Los ajustes guardados a la vez desde dos sitios ya no pueden estropearse." },
};
static const ChangeLine kV253[] = {
    { 0, "Alt + R rejoins the server you're on. You keep playing until the new client is ready.", "Alt + R te devuelve al servidor en el que estás. Sigues jugando hasta que el nuevo cliente está listo." },
    { 0, "The stopwatch can count down now. When time's up it flashes, puts a frame around Roblox and chimes until you stop it.", "El cronómetro ahora puede hacer cuenta atrás. Al acabar parpadea, pone un marco alrededor de Roblox y suena hasta que lo pares." },
    { 0, "In game, click its title to switch between stopwatch and timer, and SET to change the length.", "En el juego, haz clic en su título para cambiar entre cronómetro y cuenta atrás, y en SET para cambiar la duración." },
    { 0, "Edit your replays in the app: watch them, cut them down, and save a copy small enough for Discord.", "Edita tus repeticiones en la app: míralas, recórtalas y guarda una copia lo bastante pequeña para Discord." },
    { 0, "Anti-AFK can keep your other clients awake too, with a quick tap every few minutes.", "El anti-AFK también puede mantener despiertos tus otros clientes, con un toque rápido cada pocos minutos." },
    { 2, "Instant replay no longer starts over when you switch clients. It follows you to the client you're in, so a clip can cut from one to the other, and anti-AFK hopping between clients doesn't move it.", "La repetición ya no empieza de cero al cambiar de cliente. Te sigue al cliente en el que estás, así que un clip puede pasar de uno a otro, y el anti-AFK al saltar entre clientes no la mueve." },
    { 1, "The replay key option that used Alt + R is now Alt + V.", "La opción de tecla de repetición que usaba Alt + R ahora es Alt + V." },
};
static const ChangeLine kV252[] = {
    { 0, "New icon.", "Icono nuevo." },
    { 0, "Option to hide Noirstrap once Roblox opens from it. Off by default, in Settings.", "Opción para ocultar Noirstrap cuando Roblox se abre desde él. Viene apagada, en Ajustes." },
    { 2, "Fixed the filters panel opening as a big window when settings was minimized.", "Arreglado: el panel de filtros se abría en grande si los ajustes estaban minimizados." },
};
static const ChangeLine kV250[] = {
    { 0, "Stopwatch in the corner of Roblox. Turn it on in Overlay.", "Cronómetro en la esquina de Roblox. Se activa en Overlay." },
    { 0, "F1 starts it, pauses it and resets it. Alt + T hides it.", "F1 lo inicia, lo pausa y lo reinicia. Alt + T lo oculta." },
};
static const ChangeLine kV240[] = {
    { 0, "Six new animation sets: Decrypt, CRT, Breach, Mainframe, Corrupted and Synthwave.", "Seis sets de animación nuevos: Descifrar, CRT, Brecha, Mainframe, Corrupto y Synthwave." },
    { 0, "More intros, entrances and backgrounds to mix your own.", "Más intros, entradas y fondos para hacer tu propia mezcla." },
    { 1, "Void got its own intro.", "Vacío tiene su propia intro." },
    { 2, "Fixed intros starting halfway through.", "Arreglado: las intros empezaban a la mitad." },
    { 2, "Fixed the start menu looking broken with some animation sets.", "Arreglado: el menú de inicio se veía mal con algunos sets de animación." },
};
static const ChangeLine kV230[] = {
    { 0, "Noir is darker now. The old one is still there as Old Noir.", "Noir ahora es más oscuro. El de antes sigue ahí como Noir clásico." },
    { 0, "Animation sets in Themes: Cinematic, Void, Glitch, Terminal and more.", "Sets de animación en Temas: Cinemática, Vacío, Glitch, Terminal y más." },
    { 0, "Or mix your own intro, entrances, background and speed.", "O haz tu propia mezcla de intro, entradas, fondo y velocidad." },
};
static const ChangeLine kV220[] = {
    { 0, "Themes, from plain black and white to light mode and colour.", "Temas, desde blanco y negro hasta modo claro y color." },
    { 0, "Make your own theme with your own colours.", "Haz tu propio tema con tus colores." },
    { 1, "Anti-AFK waits until you stop moving before it switches windows.", "El anti-AFK espera a que dejes de moverte antes de cambiar de ventana." },
};
static const ChangeLine kV210[] = {
    { 0, "Anti-AFK. Turn it on in Overlay, then press Alt + A in game.", "Anti-AFK. Actívalo en Overlay y pulsa Alt + A en el juego." },
    { 0, "Ctrl + K to search everything.", "Ctrl + K para buscar lo que sea." },
    { 0, "Arrange your Roblox windows in a grid or side by side.", "Ordena tus ventanas de Roblox en cuadrícula o lado a lado." },
    { 0, "Desktop shortcuts for your games, and a Play menu in the tray.", "Accesos directos de tus juegos en el escritorio, y un menú Jugar en la bandeja." },
    { 0, "Rejoin with one click after a crash.", "Vuelve a entrar con un clic después de un crasheo." },
    { 0, "Optional Join button on your Discord status.", "Botón opcional de Unirse en tu estado de Discord." },
    { 0, "Back up and restore your settings.", "Guarda y restaura tu configuración." },
    { 1, "About shows where to download Noirstrap safely, and the file's fingerprint.", "Acerca de muestra dónde descargar Noirstrap de forma segura, y la huella del archivo." },
    { 1, "Smoother transitions and a new launch screen.", "Transiciones más suaves y una pantalla nueva al abrir Roblox." },
    { 2, "Fixed the buttons in the game list.", "Arreglados los botones de la lista de juegos." },
};
static const ChangeLine kV200[] = {
    { 0, "Noirstrap updates itself now.", "Noirstrap ahora se actualiza solo." },
    { 0, "This What's new screen.", "Esta pantalla de novedades." },
    { 1, "New intro and smoother scrolling.", "Intro nueva y desplazamiento más suave." },
};
static const ChangeLine kV190[] = {
    { 0, "Games page with your history, favorites and per-game settings.", "Página de juegos con tu historial, favoritos y ajustes por juego." },
    { 0, "Server card, auto-reconnect and instant replay.", "Tarjeta del servidor, reconexión automática y repetición instantánea." },
    { 0, "Instance manager, crosshair, mods and Spotify.", "Gestor de instancias, mira, mods y Spotify." },
};
static const ChangeLine kV180[] = {
    { 0, "Spanish, a welcome screen and an intro.", "Español, pantalla de bienvenida e intro." },
};
static const ChangeLine kV170[] = {
    { 0, "Mini music player.", "Mini reproductor de música." },
};
static const ChangeLine kV160[] = {
    { 0, "YouTube Music support.", "Soporte para YouTube Music." },
};
static const ChangeLine kV150[] = {
    { 0, "Music panel on Alt + M. Panels can be dragged around.", "Panel de música con Alt + M. Los paneles se pueden mover." },
};
static const ChangeLine kV140[] = {
    { 0, "Discord status.", "Estado en Discord." },
};
static const ChangeLine kV130[] = {
    { 0, "Installs itself and uninstalls cleanly.", "Se instala solo y se desinstala sin dejar nada." },
};
static const ChangeLine kV120[] = {
    { 1, "Tidier start menu.", "Menú de inicio más ordenado." },
};
static const ChangeLine kV110[] = {
    { 0, "Screen filters, a start menu, and Roblox updates in the background.", "Filtros de pantalla, menú de inicio, y Roblox se actualiza en segundo plano." },
};
static const ChangeLine kV100[] = {
    { 0, "First release: multi-instance, FPS unlock, tweaks and an overlay.", "Primera versión: multi-instancia, FPS sin límite, ajustes y overlay." },
};

#define NS_REL(v, y, m, d, en, es, arr) { v, y, m, d, en, es, arr, (int)(sizeof arr / sizeof arr[0]) }
static const Release kReleases[] = {
    NS_REL("2.5.5", 2026, 12, 1, "Updater check", "Prueba del actualizador", kV255),
    NS_REL("2.5.4", 2026, 11, 30, "Self-update", "Autoactualización", kV254),
    NS_REL("2.5.3", 2026, 11, 30, "Rejoin", "Volver", kV253),
    NS_REL("2.5.2", 2026, 11, 28, "Neon", "Neón", kV252),
    NS_REL("2.5.0", 2026, 11, 28, "Split", "Split", kV250),
    NS_REL("2.4.0", 2026, 11, 28, "Signal", "Señal", kV240),
    NS_REL("2.3.0", 2026, 11, 28, "Noir & Motion", "Noir y movimiento", kV230),
    NS_REL("2.2.0", 2026, 11, 28, "Themes", "Temas", kV220),
    NS_REL("2.1.0", 2026, 11, 27, "Power tools", "Herramientas", kV210),
    NS_REL("2.0.0", 2026, 11, 27, "The big one", "La grande", kV200),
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
