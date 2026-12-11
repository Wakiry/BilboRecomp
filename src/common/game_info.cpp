#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "kernel/kernel.h"

#include <windows.h>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <thread>

// keyboard as controller 1, every control of the Xbox pad:
//   left stick    ZQSD (or WASD)     right stick (camera)  IJKL
//   A             Space              X                     E
//   B             B or Backspace     Y                     R
//   left trigger  C                  right trigger         V
//   black         F                  white                 G
//   Start         Enter              Back                  Tab
//   d-pad         arrows             stick clicks L3, R3   X, N
// the mouse: movement = right stick, left click = X, right click = left trigger, middle click = R3
// F1 opens the options menu: arrows to move and change, Space or Enter to act.
namespace {

// "Mode grand écran (16:9)", the settings file's "widescreen": the 3D camera (src/game/hooks.cpp), the interface's
// proportions and the picture's shape all follow it, through app::Widescreen()
bool g_widescreen = true;
std::atomic<bool> g_menu{false};    // the options menu is open and has the keyboard
std::atomic<uint32_t> g_menu_key{0};  // the last key the menu was given, for its next frame

// "Langue", the settings file's "language", an Xbox language code. src/game/hooks.cpp applies it on the main menu;
// elsewhere it waits for the main menu or a restart. These are the languages the game has text, subtitles and voices for.
struct Language {
    uint32_t code;
    const char* name;
};
constexpr Language kLanguages[] = {{4, "Français"}, {1, "English"}, {3, "Deutsch"}, {5, "Español"}, {6, "Italiano"}};
constexpr int kLanguageCount = int(std::size(kLanguages));
uint32_t g_language = 4;       // French

// bits 0-7 d-pad up down left right, start, back, left and right stick clicks; 8-15 the analog buttons A B X Y black
// white LT RT; 16-19 left stick up down left right; 20-23 right stick up down left right
std::atomic<uint32_t> g_keys{0};

uint32_t KeyBit(uintptr_t vk) {
    switch (vk) {
    case VK_UP: return 1u << 0;
    case VK_DOWN: return 1u << 1;
    case VK_LEFT: return 1u << 2;
    case VK_RIGHT: return 1u << 3;
    case VK_RETURN: return 1u << 4;
    case VK_TAB: return 1u << 5;
    case 'X': return 1u << 6;
    case 'N': return 1u << 7;
    case VK_SPACE: return 1u << 8;
    case 'B': case VK_BACK: return 1u << 9;
    case 'E': return 1u << 10;
    case 'R': return 1u << 11;
    case 'F': return 1u << 12;
    case 'G': return 1u << 13;
    case 'C': return 1u << 14;
    case 'V': return 1u << 15;
    case 'Z': case 'W': return 1u << 16;
    case 'S': return 1u << 17;
    case 'Q': case 'A': return 1u << 18;
    case 'D': return 1u << 19;
    case 'I': return 1u << 20;
    case 'K': return 1u << 21;
    case 'J': return 1u << 22;
    case 'L': return 1u << 23;
    default: return 0;
    }
}

// The mouse: its movement is the right stick (camera and first-person aim), left click X (attack), right click the left
// trigger (targeting), middle click the right stick's click (camera). While the game's window is in front and the
// options menu closed, the cursor is hidden and held in the middle of the window; Raw Input gives the movement, so it
// has no edge to stop at.
uint32_t g_sensitivity = 100;  // the settings file's "mouse_sensitivity", percent
bool g_invert_y = false;       // "mouse_invert_y"
constexpr uint32_t kMinSensitivity = 10, kMaxSensitivity = 300;

std::atomic<bool> g_captured{false};     // the cursor is ours and the mouse plays
std::atomic<bool> g_cursor_free{false};  // the title bar or a border was clicked: leave the cursor until a click inside
std::atomic<int> g_mouse_x{0}, g_mouse_y{0};  // movement not yet taken by a pad poll, in mouse counts
std::atomic<uint32_t> g_mouse_held{0};        // buttons down, as KeyBit's bits
std::atomic<uint32_t> g_mouse_clicked{0};     // buttons pressed since the last poll, so a quick click is not missed

void ReleaseMouse() {
    if (g_captured.exchange(false)) ClipCursor(nullptr);
    g_mouse_x = 0;
    g_mouse_y = 0;
    g_mouse_held = 0;
    g_mouse_clicked = 0;
}

// each frame: Windows drops the lock on its own (Alt+Tab, a moved or resized window), so it is set again every time
void UpdateMouseCapture() {
    HWND hwnd = static_cast<HWND>(app::Window());
    if (g_menu || g_cursor_free || GetForegroundWindow() != hwnd || IsIconic(hwnd)) {
        ReleaseMouse();
        return;
    }
    RECT inside{};
    GetClientRect(hwnd, &inside);
    POINT middle{inside.right / 2, inside.bottom / 2};
    ClientToScreen(hwnd, &middle);
    RECT lock{middle.x, middle.y, middle.x + 1, middle.y + 1};
    ClipCursor(&lock);
    g_captured = true;
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);
}

// window thread, WM_INPUT
void RawMouse(intptr_t lp) {
    RAWINPUT input{};
    UINT size = sizeof(input);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        input.header.dwType != RIM_TYPEMOUSE)
        return;
    const RAWMOUSE& mouse = input.data.mouse;
    struct Button {
        USHORT down, up;
        uint32_t bit;
    };
    constexpr Button kButtons[] = {
        {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP, 1u << 10},      // X
        {RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP, 1u << 14},    // left trigger
        {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, 1u << 7}};  // right stick click
    for (const Button& b : kButtons) {
        if ((mouse.usButtonFlags & b.down) && g_captured) {
            g_mouse_held |= b.bit;
            g_mouse_clicked |= b.bit;
        }
        if (mouse.usButtonFlags & b.up) g_mouse_held &= ~b.bit;
    }
    if (g_captured && !(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
        g_mouse_x += mouse.lLastX;
        g_mouse_y += mouse.lLastY;
    }
}

// The right stick turns the camera at a speed, the mouse says how far: the stick is pushed according to the movement
// still owed, and what each poll's time turned is taken off it.
void MouseStick(input::Pad& pad) {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    static float owed_x = 0.0f, owed_y = 0.0f;
    clock::time_point now = clock::now();
    float time = (std::min)(std::chrono::duration<float>(now - last).count(), 0.05f);
    last = now;
    if (!g_captured) {
        owed_x = owed_y = 0.0f;
        return;
    }
    // mouse counts a second that hold the stick fully over
    float full = 1500.0f * 100.0f / float(std::clamp(g_sensitivity, kMinSensitivity, kMaxSensitivity));
    owed_x += float(g_mouse_x.exchange(0));
    owed_y += float(g_mouse_y.exchange(0));
    float spread = (std::max)(time, 0.04f);  // seconds a movement is spread over, to even out the mouse's reports
    auto axis = [&](float& owed, int16_t& stick, float direction) {
        owed = std::clamp(owed, -full * 0.2f, full * 0.2f);  // no long spinning after a flick
        if (std::fabs(owed) < 0.5f) {
            owed = 0.0f;
            return;
        }
        float push = std::clamp(owed / (full * spread), -1.0f, 1.0f);
        owed -= push * full * time;
        constexpr float kDeadZone = 0.25f;  // the game ignores a stick pushed less than about this
        stick = int16_t(std::copysign(kDeadZone + (1.0f - kDeadZone) * std::fabs(push), push) * direction * 32767.0f);
    };
    // the game's stick moves the camera, not the view: stick right looks left, stick up looks down. For the mouse to
    // look where it moves, x is turned around; y needs no turning, the mouse counting downwards
    axis(owed_x, pad.rx, -1.0f);
    axis(owed_y, pad.ry, g_invert_y ? -1.0f : 1.0f);
}

void OpenMouse(void* hwnd) {
    RAWINPUTDEVICE mouse{0x01, 0x02, 0, static_cast<HWND>(hwnd)};  // generic desktop, mouse
    if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) LOGE("mouse: no raw input, error %lu", GetLastError());
}

bool KeyMessage(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t*) {
    switch (msg) {
    case WM_INPUT:
        RawMouse(lp);
        return false;  // Windows cleans the report up
    case WM_KILLFOCUS:
        g_keys = 0;
        ReleaseMouse();
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_CLICKACTIVE) {  // brought to the front by a click: on the picture, or on the frame
            HWND window = static_cast<HWND>(hwnd);
            POINT at{};
            RECT inside{};
            GetCursorPos(&at);
            ScreenToClient(window, &at);
            GetClientRect(window, &inside);
            g_cursor_free = !PtInRect(&inside, at);
        } else if (LOWORD(wp) == WA_ACTIVE) {
            g_cursor_free = false;
        }
        break;
    case WM_NCLBUTTONDOWN:
        g_cursor_free = true;
        ReleaseMouse();
        break;
    case WM_LBUTTONDOWN:
        g_cursor_free = false;
        break;
    }
    if (msg != WM_KEYDOWN && msg != WM_KEYUP) return false;
    bool pressed = msg == WM_KEYDOWN && !(lp & 0x40000000);  // not a key repeat
    if (wp == VK_F1) {
        if (pressed) {
            g_menu = !g_menu;
            g_cursor_free = false;
            if (g_menu) {
                ReleaseMouse();
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));  // the arrow, before the mouse first moves
            }
        }
        g_keys = 0;
        return true;
    }
    if (g_menu) {
        if (pressed) g_menu_key = uint32_t(wp);
        if (pressed && wp == VK_ESCAPE) g_menu = false;
        return true;  // the game does not see the menu's keys
    }
    if (msg == WM_KEYDOWN) g_keys |= KeyBit(wp);
    else g_keys &= ~KeyBit(wp);
    return false;  // the runtime still sees the key
}

void KeyPad(int port, input::Pad& pad) {
    if (port != 0) return;
    uint32_t k = g_keys | g_mouse_held | g_mouse_clicked.exchange(0);
    pad.connected = true;
    pad.buttons |= uint16_t(k & 0xFF);
    for (int i = 0; i < 8; i++)
        if (k & (0x100u << i)) pad.analog[i] = 0xFF;
    // a stick axis: a held key pushes it fully, no key leaves the controller's own value
    auto axis = [k](int16_t& v, int plus, int minus) {
        if (k & (1u << plus)) v = 32767;
        if (k & (1u << minus)) v = -32767;
    };
    axis(pad.ly, 16, 17);
    axis(pad.lx, 19, 18);
    axis(pad.ry, 20, 21);
    axis(pad.rx, 23, 22);
    MouseStick(pad);
}

int LanguageIndex() {
    for (int i = 0; i < kLanguageCount; i++)
        if (kLanguages[i].code == g_language) return i;
    return 0;
}

void SetLanguage(int index) {
    g_language = kLanguages[(index + kLanguageCount) % kLanguageCount].code;
    app::Save();
}

// "Limite de FPS" is the runtime's own "fps_cap" setting (0: none); above 30, src/game/hooks.cpp also lifts the
// game's own 30 a second. VSync would hold the picture at the screen's rate, so it stays on only up to 60.
constexpr uint32_t kFpsLimits[] = {30, 60, 120, 240, 0};
constexpr int kFpsCount = int(std::size(kFpsLimits));

int FpsIndex() {
    for (int i = 0; i < kFpsCount; i++)
        if (kFpsLimits[i] == app::Get().fps_cap) return i;
    return 1;
}

void SetFpsLimit(int index) {
    uint32_t limit = kFpsLimits[(index + kFpsCount) % kFpsCount];
    app::Get().fps_cap = limit;
    app::Get().vsync = limit != 0 && limit <= 60;
    app::Save();
}

// "Mode d'affichage" is the runtime's own "display_mode" setting, applied to the window at once. Fullscreen differs
// from borderless only with a "width" and "height" in the settings file: it then switches the screen to them.
constexpr int kDisplayCount = 3;  // app::DisplayMode

void SetDisplayMode(int index) {
    app::Get().display_mode = app::DisplayMode((index + kDisplayCount) % kDisplayCount);
    app::Save();
    app::ApplyDisplay();
}

// "Filtrage anisotrope" is the runtime's own "anisotropic_filtering" setting, for 3D textures that have mip levels;
// the HUD and menus keep the game's filtering. The renderer reads it at each draw, so a change shows at once.
constexpr uint32_t kAnisoLevels[] = {0, 2, 4, 8, 16};
constexpr int kAnisoCount = int(std::size(kAnisoLevels));

int AnisoIndex() {
    for (int i = 0; i < kAnisoCount; i++)
        if (kAnisoLevels[i] == app::Get().aniso) return i;
    return kAnisoCount - 1;
}

void SetAniso(int index) {
    app::Get().aniso = kAnisoLevels[(index + kAnisoCount) % kAnisoCount];
    app::Save();
}

// "Moteur de rendu" is the runtime's own "renderer" setting: it swaps renderers at the next frame when the setting
// changes, and goes back to the old one if the new one cannot start. "Auto" is ours ("renderer_auto"): the runtime's
// choice for this PC, taken again at each start.
bool g_renderer_auto = false;
constexpr const char* kRendererNames[] = {"Auto (D3D12)", "Direct3D 12", "Direct3D 11", "Vulkan"};
constexpr app::Renderer kRenderers[] = {app::Renderer::D3D12, app::Renderer::D3D12, app::Renderer::D3D11,
                                        app::Renderer::Vulkan};  // by line of the list; the first is Auto's, unused
constexpr int kRendererCount = int(std::size(kRendererNames));

int RendererIndex() {
    if (g_renderer_auto) return 0;
    for (int i = 1; i < kRendererCount; i++)
        if (kRenderers[i] == app::Get().renderer) return i;
    return 1;
}

void SetRenderer(int index) {
    index = (index + kRendererCount) % kRendererCount;
    g_renderer_auto = index == 0;
    app::Get().renderer = g_renderer_auto ? app::DefaultRenderer() : kRenderers[index];
    app::Save();
}

// the renderer that is drawing this menu, which is not the setting's until the swap is done
const char* ActiveRenderer() {
    const char* backend = ImGui::GetIO().BackendRendererName;
    if (!backend) return "?";
    if (std::strstr(backend, "dx12")) return "Direct3D 12";
    if (std::strstr(backend, "dx11")) return "Direct3D 11";
    return std::strstr(backend, "vulkan") ? "Vulkan" : backend;
}

void SetSensitivity(int percent) {
    g_sensitivity = uint32_t(std::clamp(percent, int(kMinSensitivity), int(kMaxSensitivity)));
    app::Save();
}

// "Résolution" is the runtime's width and height, 0 the screen's own. Windowed makes the window's inside that size,
// shrunk to fit the screen; borderless draws the game at that size and stretches it over the screen; full screen
// switches the screen to it.
struct Resolution {
    uint32_t width, height;
    const char* name;
};
constexpr Resolution kResolutions[] = {{0, 0, nullptr},  // "Auto", in the menu's language
                                       {1280, 720, "1280 × 720"},
                                       {1920, 1080, "1920 × 1080"},
                                       {2560, 1440, "2560 × 1440"},
                                       {3840, 2160, "3840 × 2160"}};
constexpr int kResolutionCount = int(std::size(kResolutions));

// -1 for another size, written by hand in the settings file
int ResolutionIndex() {
    if (!app::Get().width || !app::Get().height) return 0;
    for (int i = 1; i < kResolutionCount; i++)
        if (kResolutions[i].width == app::Get().width && kResolutions[i].height == app::Get().height) return i;
    return -1;
}

void SetResolution(int index) {
    const Resolution& r = kResolutions[(index % kResolutionCount + kResolutionCount) % kResolutionCount];
    app::Get().width = r.width;
    app::Get().height = r.height;
    app::Save();
    app::ApplyDisplay();
}

// "Distance d'affichage": percent of the game's own far plane, fog and detail distances (src/game/hooks.cpp)
void SetDrawDistance(int percent) {
    app::Get().draw_distance = uint32_t(std::clamp(percent, 100, 300));
    app::Save();
}

// a new instance takes over the window, as when a title reboots itself; from its own thread, the renderer keeps going
void Restart() {
    static std::atomic<bool> restarting{false};
    if (restarting.exchange(true)) return;
    app::Save();
    std::thread([] { kernel::Relaunch("BilboRecomp"); }).detach();
}

// The menu's words, in the language selected on its "Langue" line, from the next frame on. Columns follow kLanguages.
// The runtime's font has the Latin-1 characters only: no curly apostrophe, no oe ligature.
enum Text {
    kTitle, kDisplayMode, kFullscreen, kBorderless, kWindowed, kResolution, kAutoNative, kWidescreen, kFpsLimit,
    kUnlimited, kVsyncOn, kVsyncOff, kAnisotropy, kAnisoOff, kDrawDistance, kRenderer, kActive, kSensitivity,
    kInvertY, kLanguage, kLanguageHint, kInLevelHint, kRestart, kRestartWarning, kHelpLines, kHelpValues,
    kHelpConfirm, kHelpClose, kTextCount
};
constexpr const char* kTexts[][kLanguageCount] = {
    // Français, English, Deutsch, Español, Italiano
    {"Options", "Options", "Optionen", "Opciones", "Opzioni"},
    {"Mode d'affichage", "Display mode", "Anzeigemodus", "Modo de pantalla", "Modalità schermo"},
    {"Plein écran", "Fullscreen", "Vollbild", "Pantalla completa", "Schermo intero"},
    {"Fenêtré sans bordure", "Borderless window", "Randloses Fenster", "Ventana sin bordes", "Finestra senza bordi"},
    {"Fenêtré", "Windowed", "Fenster", "Ventana", "Finestra"},
    {"Résolution", "Resolution", "Auflösung", "Resolución", "Risoluzione"},
    {"Auto (Natif)", "Auto (Native)", "Auto (Nativ)", "Auto (Nativa)", "Auto (Nativa)"},
    {"Mode grand écran (16:9)", "Widescreen mode (16:9)", "Breitbildmodus (16:9)", "Modo panorámico (16:9)",
     "Modalità widescreen (16:9)"},
    {"Limite de FPS", "FPS limit", "FPS-Begrenzung", "Límite de FPS", "Limite FPS"},
    {"Illimité", "Unlimited", "Unbegrenzt", "Ilimitado", "Illimitato"},
    {"VSync activée.", "VSync on.", "VSync aktiviert.", "VSync activada.", "VSync attivata."},
    {"VSync désactivée.", "VSync off.", "VSync deaktiviert.", "VSync desactivada.", "VSync disattivata."},
    {"Filtrage anisotrope", "Anisotropic filtering", "Anisotrope Filterung", "Filtrado anisótropo",
     "Filtro anisotropico"},
    {"Désactivé (d'origine)", "Off (original)", "Aus (Original)", "Desactivado (original)", "Disattivato (originale)"},
    {"Distance d'affichage", "Draw distance", "Sichtweite", "Distancia de dibujado", "Distanza visiva"},
    {"Moteur de rendu", "Renderer", "Grafik-Renderer", "Motor gráfico", "Motore grafico"},
    {"actif : ", "active: ", "aktiv: ", "activo: ", "attivo: "},
    {"Sensibilité souris", "Mouse sensitivity", "Mausempfindlichkeit", "Sensibilidad del ratón", "Sensibilità mouse"},
    {"Inverser l'axe Y de la souris", "Invert mouse Y axis", "Maus-Y-Achse umkehren", "Invertir eje Y del ratón",
     "Inverti asse Y del mouse"},
    {"Langue", "Language", "Sprache", "Idioma", "Lingua"},
    {"Change aussitôt au menu principal.", "The game changes at once on the main menu.",
     "Das Spiel wechselt sofort im Hauptmenü.", "El juego cambia al instante en el menú principal.",
     "Il gioco cambia subito nel menu principale."},
    {"En jeu : revenez au menu principal, ou :", "In a level: go back to the main menu, or:",
     "Im Level: zurück zum Hauptmenü, oder:", "En un nivel: vuelve al menú principal, o:",
     "In un livello: torna al menu principale, oppure:"},
    {"Redémarrer le jeu maintenant", "Restart the game now", "Spiel jetzt neu starten", "Reiniciar el juego ahora",
     "Riavvia il gioco adesso"},
    {"La progression non sauvegardée sera perdue.", "Unsaved progress will be lost.",
     "Nicht gespeicherter Fortschritt geht verloren.", "Se perderá el progreso no guardado.",
     "I progressi non salvati andranno persi."},
    {"Haut / Bas : choisir la ligne", "Up / Down: choose a line", "Auf / Ab: Zeile wählen",
     "Arriba / Abajo: elegir línea", "Su / Giù: scegliere la riga"},
    {"Gauche / Droite : changer la valeur", "Left / Right: change the value", "Links / Rechts: Wert ändern",
     "Izquierda / Derecha: cambiar el valor", "Sinistra / Destra: cambiare il valore"},
    {"Espace ou Entrée : valider", "Space or Enter: confirm", "Leertaste oder Eingabe: bestätigen",
     "Espacio o Intro: confirmar", "Spazio o Invio: confermare"},
    {"F1 ou Échap : fermer", "F1 or Esc: close", "F1 oder Esc: schließen", "F1 o Esc: cerrar", "F1 o Esc: chiudere"},
};
static_assert(std::size(kTexts) == kTextCount);

const char* Tr(Text text) { return kTexts[text][LanguageIndex()]; }

// a widget's label with a fixed ImGui id, so the widget stays the same one when its words change
std::string Label(Text text, const char* id) { return std::string(Tr(text)) + "###" + id; }

// the lines under a setting, set in from the marker column
void Note(Text text) { ImGui::Text("  %s", Tr(text)); }

void OptionsMenu(double) {
    static int row = 0;  // the keyboard's line: display, resolution, widescreen, FPS, anisotropy, distance, renderer, sensitivity, invert Y, language, restart
    ImGuiIO& io = ImGui::GetIO();
    UpdateMouseCapture();  // hides Windows' cursor while the mouse plays; it shows over the menu
    uint32_t key = g_menu_key.exchange(0);
    if (!g_menu) return;

    bool changed = g_language != app::ActiveLanguage();
    int rows = changed ? 11 : 10;
    if (key == VK_UP) row--;
    if (key == VK_DOWN) row++;
    row = (row % rows + rows) % rows;
    bool act = key == VK_SPACE || key == VK_RETURN;
    int display = int(app::Get().display_mode);
    if (row == 0 && (act || key == VK_RIGHT)) SetDisplayMode(display + 1);
    if (row == 0 && key == VK_LEFT) SetDisplayMode(display - 1);
    if (row == 1 && (act || key == VK_RIGHT)) SetResolution(ResolutionIndex() + 1);
    if (row == 1 && key == VK_LEFT) SetResolution(ResolutionIndex() - 1);
    if (row == 2 && act) {
        g_widescreen = !g_widescreen;
        app::Save();
    }
    if (row == 3 && (act || key == VK_RIGHT)) SetFpsLimit(FpsIndex() + 1);
    if (row == 3 && key == VK_LEFT) SetFpsLimit(FpsIndex() - 1);
    if (row == 4 && (act || key == VK_RIGHT)) SetAniso(AnisoIndex() + 1);
    if (row == 4 && key == VK_LEFT) SetAniso(AnisoIndex() - 1);
    if (row == 5 && key == VK_RIGHT) SetDrawDistance(int(app::Get().draw_distance) + 10);
    if (row == 5 && key == VK_LEFT) SetDrawDistance(int(app::Get().draw_distance) - 10);
    if (row == 6 && (act || key == VK_RIGHT)) SetRenderer(RendererIndex() + 1);
    if (row == 6 && key == VK_LEFT) SetRenderer(RendererIndex() - 1);
    if (row == 7 && key == VK_RIGHT) SetSensitivity(int(g_sensitivity) + 10);
    if (row == 7 && key == VK_LEFT) SetSensitivity(int(g_sensitivity) - 10);
    if (row == 8 && act) {
        g_invert_y = !g_invert_y;
        app::Save();
    }
    if (row == 9 && (act || key == VK_RIGHT)) SetLanguage(LanguageIndex() + 1);
    if (row == 9 && key == VK_LEFT) SetLanguage(LanguageIndex() - 1);
    if (row == 10 && act) Restart();

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin(Label(kTitle, "options").c_str(), nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs);
    ImGui::SetWindowFontScale((std::max)(io.DisplaySize.y / 540.0f, 1.0f));  // readable at 4K; windows.h has max
    auto marker = [](int line) {
        ImGui::TextUnformatted(row == line ? ">" : " ");
        ImGui::SameLine();
    };

    marker(0);
    display = int(app::Get().display_mode);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 13.0f);
    const char* displays[kDisplayCount] = {Tr(kFullscreen), Tr(kBorderless), Tr(kWindowed)};
    if (ImGui::Combo(Label(kDisplayMode, "display").c_str(), &display, displays, kDisplayCount)) SetDisplayMode(display);

    marker(1);
    int resolution = ResolutionIndex();
    std::string custom = std::to_string(app::Get().width) + " × " + std::to_string(app::Get().height);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    auto name = [](int i) { return kResolutions[i].name ? kResolutions[i].name : Tr(kAutoNative); };
    if (ImGui::BeginCombo(Label(kResolution, "resolution").c_str(), resolution < 0 ? custom.c_str() : name(resolution))) {
        for (int i = 0; i < kResolutionCount; i++)
            if (ImGui::Selectable(name(i), i == resolution)) SetResolution(i);
        ImGui::EndCombo();
    }

    marker(2);
    if (ImGui::Checkbox(Label(kWidescreen, "widescreen").c_str(), &g_widescreen)) app::Save();

    marker(3);
    int fps = FpsIndex();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    const char* limits[kFpsCount] = {"30 FPS", "60 FPS", "120 FPS", "240 FPS", Tr(kUnlimited)};
    if (ImGui::Combo(Label(kFpsLimit, "fps").c_str(), &fps, limits, kFpsCount)) SetFpsLimit(fps);
    Note(app::Get().vsync ? kVsyncOn : kVsyncOff);

    marker(4);
    int aniso = AnisoIndex();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    const char* levels[kAnisoCount] = {Tr(kAnisoOff), "2x", "4x", "8x", "16x"};
    if (ImGui::Combo(Label(kAnisotropy, "aniso").c_str(), &aniso, levels, kAnisoCount)) SetAniso(aniso);

    marker(5);
    int distance = int(app::Get().draw_distance);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    if (ImGui::SliderInt(Label(kDrawDistance, "distance").c_str(), &distance, 100, 300, "%d %%", ImGuiSliderFlags_AlwaysClamp))
        SetDrawDistance(distance);

    marker(6);
    int renderer = RendererIndex();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    if (ImGui::Combo(Label(kRenderer, "renderer").c_str(), &renderer, kRendererNames, kRendererCount)) SetRenderer(renderer);
    ImGui::SameLine();
    ImGui::Text("  (%s%s)", Tr(kActive), ActiveRenderer());

    marker(7);
    int sensitivity = int(g_sensitivity);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    if (ImGui::SliderInt(Label(kSensitivity, "sensitivity").c_str(), &sensitivity, int(kMinSensitivity), int(kMaxSensitivity), "%d %%",
                         ImGuiSliderFlags_AlwaysClamp))
        g_sensitivity = uint32_t(sensitivity);
    if (ImGui::IsItemDeactivatedAfterEdit()) app::Save();  // once, when the slider is let go

    marker(8);
    if (ImGui::Checkbox(Label(kInvertY, "invert_y").c_str(), &g_invert_y)) app::Save();

    marker(9);
    const char* names[kLanguageCount];
    for (int i = 0; i < kLanguageCount; i++) names[i] = kLanguages[i].name;
    int index = LanguageIndex();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    if (ImGui::Combo(Label(kLanguage, "language").c_str(), &index, names, kLanguageCount)) SetLanguage(index);
    Note(kLanguageHint);

    if (changed && g_language != app::ActiveLanguage()) {
        Note(kInLevelHint);
        marker(10);
        if (ImGui::Button(Label(kRestart, "restart").c_str())) Restart();
        Note(kRestartWarning);
    }

    ImGui::Separator();
    for (Text help : {kHelpLines, kHelpValues, kHelpConfirm, kHelpClose}) ImGui::TextUnformatted(Tr(help));
    ImGui::End();
}

}  // namespace

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Bilbo le Hobbit",          // window and splash
    .short_title = L"Bilbo",              // message boxes
    .name = L"Bilbo",                     // window classes, crash dumps, handover event
    .log = "game",                        // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "BilboRecomp"}}, // each recompiled xbe and its exe, for title launches
    .options = {{"widescreen", &g_widescreen, nullptr},  // game settings kept in the settings file
                {"language", nullptr, &g_language},
                {"mouse_sensitivity", nullptr, &g_sensitivity},
                {"mouse_invert_y", &g_invert_y, nullptr},
                {"renderer_auto", &g_renderer_auto, nullptr}},
    .load = nullptr,                      // reads more from the settings file's toml::table
    .save = nullptr,                      // writes more into it
    .init = [] { if (g_renderer_auto) app::Get().renderer = app::DefaultRenderer(); },  // after the settings load
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = OpenMouse,                  // the game window is up
    .message = KeyMessage,                // window messages first; true takes one
    .ui = OptionsMenu,                    // ImGui drawing each frame
    .pad = KeyPad,                        // changes a polled pad
    .rumble = nullptr,                    // changes a rumble before it is set
    // the releases this executable runs, by their default.xbe's SHA-1, each with its own config (told apart by the
    // entry point): config/game.toml and config/game_us.toml. Both discs have the five languages of kLanguages.
    .releases = {{"default.xbe", "5490a7421ffc362b429ae8f5afcf2da9a02c6600"},    // Europe
                 {"default.xbe", "3a71a6dd824975eef1e769b71905a9ac441aa041"}},  // USA, Asia
};
