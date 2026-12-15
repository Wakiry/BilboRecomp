// Hooks for default.xbe, shared by the European and the USA / Asia releases. A strong definition replaces the
// recompiled function of that name; each release's config (config/game.toml, config/game_us.toml) gives its address in
// [names], and its variables' in [data], read with SYM(). For example:
//
// #include "xdk/hle.h"
//
// X86_EXTERN_FUNC(__imp__sub_Name);
// X86_FUNC(sub_Name) {
//     __imp__sub_Name(ctx, base);  // the original
// }

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

// 16:9 for a 4:3 game. The title never looks at the console's widescreen flag, so a widescreen output would show its
// 640x480 frame stretched by 4/3. These hooks have the 3D camera see 4/3 as much to the sides, the vertical field of
// view unchanged. The camera is the engine's `view` class (names from default.map): +4C viewport left, +50 top,
// +54 right, +58 bottom, +5C right - left, +70 non zero when orthographic, +88 dirty flags.
namespace {

constexpr float kSqueeze = 0.75f;  // (4/3) / (16/9)

template <class T>
T Read(const uint8_t* base, uint32_t va) {
    T v;
    std::memcpy(&v, base + va, sizeof(v));
    return v;
}

void WriteFloat(uint8_t* base, uint32_t va, float v) { std::memcpy(base + va, &v, sizeof(v)); }
void ScaleFloat(uint8_t* base, uint32_t va, float by) { WriteFloat(base, va, Read<float>(base, va) * by); }

// the cameras that draw to the screen: perspective, with a 4:3 or wider viewport. Squarer ones draw into textures.
bool Corrected(const uint8_t* base, uint32_t view) {
    if (!app::Widescreen() || Read<uint32_t>(base, view + 0x70)) return false;
    int w = Read<int>(base, view + 0x54) - Read<int>(base, view + 0x4C) + 1;
    int h = Read<int>(base, view + 0x58) - Read<int>(base, view + 0x50) + 1;
    return w >= 320 && w * 10 >= h * 13;
}

}  // namespace

// Points the CPU places on screen (markers over enemies) are left in 4:3 pixels: they are drawn as 2D, which the
// Direct3D layer narrows around the centre along with the rest of the interface, onto the spot the 3D shows.

// The story videos are 640x320 pictures the game writes into its 640x480 back buffer with black above and below; a
// 16:9 output shows black there too. On such an output the picture is enlarged to the back buffer's height, in its own
// proportions once presented (4/3 wider than the buffer), and loses some 5% on each side. Other videos are left alone.
namespace {
constexpr uint32_t kScreenW = 640, kScreenH = 480, kStoryH = 320;

// a and b mixed, f/256 of b, on the four 8 bit channels of a pixel
uint32_t Mix(uint32_t a, uint32_t b, uint32_t f) {
    const uint32_t low = ((a & 0x00FF00FF) * (256 - f) + (b & 0x00FF00FF) * f) >> 8;
    const uint32_t high = ((a >> 8) & 0x00FF00FF) * (256 - f) + ((b >> 8) & 0x00FF00FF) * f;
    return (low & 0x00FF00FF) | (high & 0xFF00FF00);
}

// picture: the first of the story video's rows in the back buffer
void EnlargeStoryVideo(uint8_t* picture, uint32_t pitch) {
    static std::vector<uint32_t> source(kScreenW * kStoryH);
    for (uint32_t y = 0; y < kStoryH; y++) std::memcpy(&source[y * kScreenW], picture + size_t(y) * pitch, kScreenW * 4);
    // the middle of the picture that fills the screen: 320 rows become 480, and 3/4 of that enlargement across
    constexpr float kDown = float(kStoryH) / kScreenH, kAcross = kDown / 0.75f;
    constexpr float kLeft = (kScreenW - kScreenW * kAcross) * 0.5f;
    uint8_t* screen = picture - size_t((kScreenH - kStoryH) / 2 - 4) * pitch;  // where the game placed the picture
    static uint32_t line[kScreenW];
    for (uint32_t y = 0; y < kScreenH; y++) {
        const float sy = std::clamp((y + 0.5f) * kDown - 0.5f, 0.0f, float(kStoryH - 1));
        const uint32_t y0 = uint32_t(sy), y1 = std::min(y0 + 1, kStoryH - 1), fy = uint32_t((sy - y0) * 256.0f);
        for (uint32_t x = 0; x < kScreenW; x++) {
            const float sx = std::clamp(kLeft + (x + 0.5f) * kAcross - 0.5f, 0.0f, float(kScreenW - 1));
            const uint32_t x0 = uint32_t(sx), x1 = std::min(x0 + 1, kScreenW - 1), fx = uint32_t((sx - x0) * 256.0f);
            line[x] = Mix(Mix(source[y0 * kScreenW + x0], source[y0 * kScreenW + x1], fx),
                          Mix(source[y1 * kScreenW + x0], source[y1 * kScreenW + x1], fx), fy);
        }
        std::memcpy(screen + size_t(y) * pitch, line, sizeof(line));
    }
}
}  // namespace

// BinkCopyToBuffer(bink, destination, pitch, height, x, y, flags); a bink starts with the video's width and height
X86_EXTERN_FUNC(__imp__sub_BinkCopyToBuffer);
X86_FUNC(sub_BinkCopyToBuffer) {
    const uint32_t bink = Read<uint32_t>(base, ctx.esp + 4), to = Read<uint32_t>(base, ctx.esp + 8),
                   pitch = Read<uint32_t>(base, ctx.esp + 12);
    __imp__sub_BinkCopyToBuffer(ctx, base);
    if (app::Widescreen() && Read<uint32_t>(base, bink) == kScreenW && Read<uint32_t>(base, bink + 4) == kStoryH &&
        pitch >= kScreenW * 4)
        EnlargeStoryVideo(base + to, pitch);
}

// view::UpdateV2C(): the projection matrix, computed again when flag 4 is set. [0][0] is at +10C. The flag is set
// every time, so that switching the option takes effect at once.
X86_EXTERN_FUNC(__imp__sub_View_UpdateV2C);
X86_FUNC(sub_View_UpdateV2C) {
    uint32_t view = ctx.ecx;
    uint32_t flags = Read<uint32_t>(base, view + 0x88) | 0x4;
    std::memcpy(base + view + 0x88, &flags, sizeof(flags));
    __imp__sub_View_UpdateV2C(ctx, base);
    if (Corrected(base, view)) ScaleFloat(base, view + 0x10C, kSqueeze);
}

// view::GetViewPlanes(x0, y0, x1, y1, ...): the culling planes around a rectangle in pixels from the centre. Widened,
// or the scenery would vanish at the new edges.
X86_EXTERN_FUNC(__imp__sub_View_GetViewPlanes);
X86_FUNC(sub_View_GetViewPlanes) {
    if (Corrected(base, ctx.ecx)) {
        ScaleFloat(base, ctx.esp + 4, 1.0f / kSqueeze);
        ScaleFloat(base, ctx.esp + 12, 1.0f / kSqueeze);
    }
    __imp__sub_View_GetViewPlanes(ctx, base);
}

// view::RayFromScreen(p0, p1, x, y, system): the ray under a screen pixel, x from the viewport's left. The screen's
// own edges now see further out; pixels inside it are the interface's, which are narrowed to match the 3D.
X86_EXTERN_FUNC(__imp__sub_View_RayFromScreen);
X86_FUNC(sub_View_RayFromScreen) {
    if (Corrected(base, ctx.ecx)) {
        float width = float(Read<int>(base, ctx.ecx + 0x5C));
        float x = Read<float>(base, ctx.esp + 12);
        if (x <= 0.0f || x >= width) WriteFloat(base, ctx.esp + 12, width * 0.5f + (x - width * 0.5f) / kSqueeze);
    }
    __imp__sub_View_RayFromScreen(ctx, base);
}

// "Distance d'affichage": the far plane, the fog and the distances at which scenery disappears, all by the same factor.
namespace {

float DrawDistance() { return float(std::clamp(app::Get().draw_distance, 100u, 300u)) / 100.0f; }

}  // namespace

// view::SetZLimits(near, far). The world's cameras ask for 50000; the small 3D views of the interface (far 1000) are
// left alone. The sky is drawn around the camera, so a further far plane keeps it.
X86_EXTERN_FUNC(__imp__sub_View_SetZLimits);
X86_FUNC(sub_View_SetZLimits) {
    if (Read<float>(base, ctx.esp + 8) >= 10000.0f) ScaleFloat(base, ctx.esp + 8, DrawDistance());
    __imp__sub_View_SetZLimits(ctx, base);
}

// the engine's SetRenderState(state, value): 5E and 5F are D3DRS_FOGSTART and D3DRS_FOGEND, floats
X86_EXTERN_FUNC(__imp__sub_Eng_SetRenderState);
X86_FUNC(sub_Eng_SetRenderState) {
    uint32_t state = Read<uint32_t>(base, ctx.esp + 4);
    if (state == 0x5E || state == 0x5F) ScaleFloat(base, ctx.esp + 8, DrawDistance());
    __imp__sub_Eng_SetRenderState(ctx, base);
}

// obj_mgr::SolveVisibleObjects(view), each frame. The distances it and the clutter manager go by are numbers in the
// game's data that nothing else reads, written here from their original values:
// Game_SmallObjectDistance: beyond 5000, small objects are not drawn.
// Game_ClutterNear, Game_ClutterFar: each kind of clutter (grass, small props) appears within 0.9 of its distance, goes beyond 1.1 of it.
X86_EXTERN_FUNC(__imp__sub_ObjMgr_SolveVisibleObjects);
X86_FUNC(sub_ObjMgr_SolveVisibleObjects) {
    float by = DrawDistance();
    WriteFloat(base, SYM(Game_SmallObjectDistance), 5000.0f * by);
    WriteFloat(base, SYM(Game_ClutterNear), 0.9f * by);
    WriteFloat(base, SYM(Game_ClutterFar), 1.1f * by);
    __imp__sub_ObjMgr_SolveVisibleObjects(ctx, base);
}

// Changing the language without restarting. The engine keeps the language's name ("FRE") and builds every
// path with it: text tables, subtitles and voices. Subtitles and voices are loaded with each level, the menu's text
// tables once at boot. So on the main menu, with no level loaded, loading those tables again is the whole change. In a
// level its voices and subtitles would stay in the old language: there the options menu offers a restart instead.
namespace {

bool g_reloading = false;                               // game thread only

using GuestFunction = void (*)(X86Context& __restrict, uint8_t*);

// calls a thiscall guest function on a copy of the registers, below the caller's stack
void CallGuest(const X86Context& from, uint8_t* base, GuestFunction function, uint32_t self,
               std::initializer_list<uint32_t> args = {}, uint32_t reserve = 0) {
    X86Context ctx = from;
    ctx.esp -= reserve;
    auto push = [&](uint32_t v) {
        ctx.esp -= 4;
        std::memcpy(base + ctx.esp, &v, sizeof(v));
    };
    for (auto it = std::rbegin(args); it != std::rend(args); ++it) push(*it);
    push(0);  // the return address, never jumped to
    ctx.ecx = self;
    function(ctx, base);
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_FrontEnd_LoadUiStrings);  // loads the "ui" table in the console's language, and sets the name
X86_EXTERN_FUNC(__imp__sub_Chapters_LoadDescriptions);  // loads the chapters' descriptions
X86_EXTERN_FUNC(__imp__sub_Quests_LoadDescriptions);  // loads the quests' names and descriptions
X86_EXTERN_FUNC(__imp__sub_StringMgr_UnloadTable);  // string_mgr::UnloadTable(name)
X86_EXTERN_FUNC(__imp__sub_StringMgr_LoadTable);  // string_mgr::LoadTable(name, path)

// while reloading, the "ui" file is also loaded again as "Strings", as the boot did from inside a larger function
X86_FUNC(sub_StringMgr_LoadTable) {
    uint32_t name = Read<uint32_t>(base, ctx.esp + 4);
    uint32_t path = Read<uint32_t>(base, ctx.esp + 8);
    if (!g_reloading || name != SYM(Game_StrUi)) {
        __imp__sub_StringMgr_LoadTable(ctx, base);
        return;
    }
    // the path is in a buffer the next resource lookup reuses
    char copy[260] = {};
    std::strncpy(copy, reinterpret_cast<const char*>(base + path), sizeof(copy) - 1);
    X86Context before = ctx;
    __imp__sub_StringMgr_LoadTable(ctx, base);
    uint32_t kept = before.esp - 0x400;
    std::memcpy(base + kept, copy, sizeof(copy));
    CallGuest(before, base, __imp__sub_StringMgr_UnloadTable, SYM(Game_StringMgr), {SYM(Game_StrStrings)}, 0x400);
    CallGuest(before, base, __imp__sub_StringMgr_LoadTable, SYM(Game_StringMgr), {SYM(Game_StrStrings), kept}, 0x400);
}

namespace {

// the last frame's time as a share of the console's 1/30 s, at most 1: what a step meant for one frame counts for
float g_frame_share = 1.0f;

void TimeFrame() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    clock::time_point now = clock::now();
    float share = std::chrono::duration<float>(now - last).count() * 30.0f;
    last = now;
    g_frame_share = app::Get().fps_cap == 30 ? 1.0f : std::min(share, 1.0f);
}

// a function's first argument, a float step the game gives it each frame
void ScaleStep(uint8_t* base, const X86Context& ctx) {
    WriteFloat(base, ctx.esp + 4, Read<float>(base, ctx.esp + 4) * g_frame_share);
}

// the frames shown a second, in the log every 5 seconds
void LogFrameRate() {
    using clock = std::chrono::steady_clock;
    static clock::time_point since = clock::now();
    static uint32_t frames = 0;
    frames++;
    double seconds = std::chrono::duration<double>(clock::now() - since).count();
    if (seconds < 5.0) return;
    LOGR("FPS: %.1f (limit %u, vsync %d)", frames / seconds, app::Get().fps_cap, int(app::Get().vsync));
    since = clock::now();
    frames = 0;
}

}  // namespace

// eng_PageFlip(): the end of every frame, in the menus as in the levels, between two frames' drawing. The front end's
// update calls it first, then acts on its state: 6 is the main menu waiting, 5 closes the dialog on top and opens the
// main menu. An open dialog keeps the labels it was made with, so after a change the main menu is made again.
X86_EXTERN_FUNC(__imp__sub_Eng_PageFlip);
X86_FUNC(sub_Eng_PageFlip) {
    // The title waits here for two vertical blanks since the last frame ([Game_BlanksPerFrame] of [Game_BlankMs] ms each): 30 a
    // second. Above that setting the wait is told no time is needed, and the runtime's own limit (fps_cap) paces the
    // frames; the game moves things by the time each frame took.
    bool faster = app::Get().fps_cap != 30;
    uint32_t blanks = Read<uint32_t>(base, SYM(Game_BlanksPerFrame));
    float blank_ms = Read<float>(base, SYM(Game_BlankMs));
    if (faster) {
        uint32_t one = 1;
        std::memcpy(base + SYM(Game_BlanksPerFrame), &one, sizeof(one));
        WriteFloat(base, SYM(Game_BlankMs), 0.0f);
    }
    __imp__sub_Eng_PageFlip(ctx, base);
    if (faster) {
        std::memcpy(base + SYM(Game_BlanksPerFrame), &blanks, sizeof(blanks));
        WriteFloat(base, SYM(Game_BlankMs), blank_ms);
    }
    TimeFrame();
    LogFrameRate();
    static uint32_t menu_depth = 0;  // dialogs open when it is the main menu alone
    static bool stale = false;       // the main menu on screen still has the old labels
    if (Read<int>(base, SYM(Game_FrontEnd) + 0x78) != 6 || Read<int>(base, SYM(Game_FrontEnd) + 0x7C) != -1) {
        menu_depth = 0;
        stale = false;
        return;
    }
    // the interface's user, its count of open dialogs
    uint32_t depth = Read<uint32_t>(base, Read<uint32_t>(base, SYM(Game_UiUser)) + 0xAC8);
    if (!menu_depth || depth < menu_depth) menu_depth = depth;

    uint32_t wanted = app::WantedLanguage();
    if (wanted != app::ActiveLanguage()) {
        LOGR("Language: reloading the texts, %u -> %u", app::ActiveLanguage(), wanted);
        app::SetActiveLanguage(wanted);
        g_reloading = true;
        CallGuest(ctx, base, __imp__sub_FrontEnd_LoadUiStrings, SYM(Game_FrontEnd));
        g_reloading = false;
        // the chapters' descriptions are loaded as at boot, when the level number is still 0
        uint32_t level = Read<uint32_t>(base, SYM(Game_FrontEnd) + 0x7C), boot = 0;
        std::memcpy(base + SYM(Game_FrontEnd) + 0x7C, &boot, sizeof(boot));
        CallGuest(ctx, base, __imp__sub_Chapters_LoadDescriptions, SYM(Game_ChapterMgr));
        std::memcpy(base + SYM(Game_FrontEnd) + 0x7C, &level, sizeof(level));
        CallGuest(ctx, base, __imp__sub_Quests_LoadDescriptions, SYM(Game_QuestMgr));
        LOGR("Language: done");
        stale = true;
    }
    if (stale && depth == menu_depth) {  // no submenu over it
        stale = false;
        uint32_t open_main_menu = 5;
        std::memcpy(base + SYM(Game_FrontEnd) + 0x78, &open_main_menu, sizeof(open_main_menu));
    }
}

// The interface does not use the clock: its animations, scrolling lists and the repeat of a
// held direction advance by a fixed step each frame, one console frame's worth, so they ran faster the higher the limit.
// The step is scaled to the time the frame really took.
X86_EXTERN_FUNC(__imp__sub_Ui_Input);
X86_FUNC(sub_Ui_Input) {
    ScaleStep(base, ctx);
    __imp__sub_Ui_Input(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Ui_Animate);
X86_FUNC(sub_Ui_Animate) {
    ScaleStep(base, ctx);
    __imp__sub_Ui_Animate(ctx, base);
}

// these two also get the real time of a frame from the world's update, which is left alone: only the fixed step of the
// waiting loops (saving, loading) is scaled
constexpr uint32_t kWaitingStep = 0x3D08AB86;  // about 1/30 s

X86_EXTERN_FUNC(__imp__sub_Ui_UpdateAudio);
X86_FUNC(sub_Ui_UpdateAudio) {
    if (Read<uint32_t>(base, ctx.esp + 4) == kWaitingStep) ScaleStep(base, ctx);
    __imp__sub_Ui_UpdateAudio(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Ui_UpdateStreams);
X86_FUNC(sub_Ui_UpdateStreams) {
    if (Read<uint32_t>(base, ctx.esp + 4) == kWaitingStep) ScaleStep(base, ctx);
    __imp__sub_Ui_UpdateStreams(ctx, base);
}

// For what counts calls instead of time: true as often as the console would have shown a frame. `due` is the caller's
// own, the console frames not yet given to it.
namespace {
bool ConsoleFrameDue(float& due) {
    due += g_frame_share;
    if (due < 1.0f) return false;
    due -= 1.0f;
    return true;
}
}  // namespace

// The ladybirds take one step a call, turning at random: they are updated only as often as on the console.
X86_EXTERN_FUNC(__imp__sub_Ui_UpdateLadybirds);
X86_FUNC(sub_Ui_UpdateLadybirds) {
    static float due = 0.0f;
    if (!ConsoleFrameDue(due)) {
        ctx.esp += 4;  // return without doing anything
        return;
    }
    __imp__sub_Ui_UpdateLadybirds(ctx, base);
}

// The lockpicking game of the chests takes a fixed time off its clock and turns its dials a step every call: at high
// frame rates it ran out before a chest could be opened.
namespace {
uint32_t g_lock_steps = 0;  // the steps the lockpicking game has taken
}  // namespace

X86_EXTERN_FUNC(__imp__sub_Ui_LockPickUpdate);
X86_FUNC(sub_Ui_LockPickUpdate) {
    static float due = 0.0f;
    if (!ConsoleFrameDue(due)) {
        ctx.eax = 0;  // still being played
        ctx.esp += 4;
        return;
    }
    g_lock_steps++;
    __imp__sub_Ui_LockPickUpdate(ctx, base);
}

// Two of the locks have a mark going round. The step sets the angle it turns by, and each draw of the lock being picked
// turns the mark by that angle again: on screen it ran ahead of where the game counts it. Only the first draw after a
// step turns it.
namespace {
void DrawLockOncePerStep(void (*draw)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base, uint32_t angle_at,
                         uint32_t& drawn) {
    const bool picked = Read<uint32_t>(base, ctx.ecx + 0x18) != 0;  // the other locks' draws turn nothing
    if (!picked || drawn != g_lock_steps) {
        if (picked) drawn = g_lock_steps;
        draw(ctx, base);
        return;
    }
    const uint32_t at = ctx.ecx + angle_at, angle = Read<uint32_t>(base, at), none = 0;
    std::memcpy(base + at, &none, sizeof(none));
    draw(ctx, base);
    std::memcpy(base + at, &angle, sizeof(angle));
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_Ui_DrawLockWheel);
X86_FUNC(sub_Ui_DrawLockWheel) {
    static uint32_t drawn = 0;
    DrawLockOncePerStep(__imp__sub_Ui_DrawLockWheel, ctx, base, 0x2C4, drawn);
}

X86_EXTERN_FUNC(__imp__sub_Ui_DrawLockDial);
X86_FUNC(sub_Ui_DrawLockDial) {
    static uint32_t drawn = 0;
    DrawLockOncePerStep(__imp__sub_Ui_DrawLockDial, ctx, base, 0xBC, drawn);
}

// The lockpicking screen's frame is a picture as wide as the screen. On a 16:9 output the Direct3D layer leaves 2D
// that wide stretched (it is taken for a backdrop) and narrows the rest around the centre: the frame's bars no longer
// lay over the shutters and locks. Drawn 2 pixels in from each edge, the frame is narrowed with them.
namespace {
bool g_drawing_lock = false;
}

X86_EXTERN_FUNC(__imp__sub_Ui_DrawLockPick);
X86_FUNC(sub_Ui_DrawLockPick) {
    g_drawing_lock = true;
    __imp__sub_Ui_DrawLockPick(ctx, base);
    g_drawing_lock = false;
}

X86_EXTERN_FUNC(__imp__sub_Ui_DrawSprite);
X86_FUNC(sub_Ui_DrawSprite) {
    if (!g_drawing_lock || !app::Widescreen()) {
        __imp__sub_Ui_DrawSprite(ctx, base);
        return;
    }
    const uint32_t sprite = ctx.ecx;
    constexpr uint32_t kCornerX[4] = {0x00, 0x0C, 0x18, 0x24};
    float x[4], lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 4; i++) {
        x[i] = Read<float>(base, sprite + kCornerX[i]);
        lo = std::min(lo, x[i]);
        hi = std::max(hi, x[i]);
    }
    const bool full = lo <= 1.0f && hi >= float(kScreenW) - 2.0f;
    if (full)
        for (int i = 0; i < 4; i++)
            WriteFloat(base, sprite + kCornerX[i], lo + 2.0f + (x[i] - lo) * (hi - lo - 4.0f) / (hi - lo));
    __imp__sub_Ui_DrawSprite(ctx, base);
    if (full)
        for (int i = 0; i < 4; i++) WriteFloat(base, sprite + kCornerX[i], x[i]);
}

// The lock's clock asks for a tick or a tock, in turn, each time its marker has moved 5 pixels. At 30 FPS only every
// other one is heard (measured on the sound output), at higher frame rates all of them: the clock sounded twice as
// fast. The two are the same sound, so above 30 FPS the tocks are not started.
//
// While Bilbo climbs a rope, a chain or a vine, the game starts its climbing sound again every frame. At 30 FPS that
// is every 1/30 s; with no limit it was every 2 or 3 ms and the overlapping starts sounded like an echo. Above 30 FPS
// the climbing sound is started at most once per console frame.
X86_EXTERN_FUNC(__imp__sub_Sound_Play);
X86_FUNC(sub_Sound_Play) {
    static float climb_due = 1.0f;  // console frames since the last climbing sound
    if (g_frame_share < 1.0f) {
        const uint32_t name = Read<uint32_t>(base, ctx.esp + 4);
        char text[15] = {};
        for (uint32_t i = 0; name && i < 14; ++i) text[i] = static_cast<char>(Read<uint8_t>(base, name + i));
        if (std::strcmp(text, "BilboRopeClimb") == 0) {
            climb_due += g_frame_share;
            if (climb_due < 1.0f) {
                ctx.eax = 0;   // no sound: the game keeps 0 for its handle
                ctx.esp += 12;  // the return address and the two arguments
                return;
            }
            climb_due = std::min(climb_due - 1.0f, 1.0f);
        }
    }
    if (g_frame_share < 1.0f && Read<uint32_t>(base, ctx.esp + 4) == SYM(Game_StrLockTock)) {
        ctx.eax = 0;   // no sound: the game keeps 0 for its handle
        ctx.esp += 12;  // the return address and the two arguments
        return;
    }
    __imp__sub_Sound_Play(ctx, base);
}

// The cursor of the inventory and of the buy and sell screen blinks by counting draws. On the draws the console would not
// have made, the count is kept from reaching the next blink and put back afterwards.
namespace {
void DrawWithConsoleBlink(void (*draw)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base, uint32_t count_at,
                          float& due) {
    if (ConsoleFrameDue(due)) {
        draw(ctx, base);
        return;
    }
    const int32_t count = Read<int32_t>(base, count_at), held = 1;
    std::memcpy(base + count_at, &held, sizeof(held));
    draw(ctx, base);
    std::memcpy(base + count_at, &count, sizeof(count));
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_Ui_DrawInventory);
X86_FUNC(sub_Ui_DrawInventory) {
    static float due = 0.0f;
    DrawWithConsoleBlink(__imp__sub_Ui_DrawInventory, ctx, base, ctx.ecx + 0x444, due);
}

X86_EXTERN_FUNC(__imp__sub_Ui_DrawVendor);
X86_FUNC(sub_Ui_DrawVendor) {
    static float due = 0.0f;
    DrawWithConsoleBlink(__imp__sub_Ui_DrawVendor, ctx, base, ctx.ecx + 0x4BC, due);
}

// the turn each draw adds to the angle (+4 of the view) is scaled like the other steps
X86_EXTERN_FUNC(__imp__sub_Ui_DrawItemView);
X86_FUNC(sub_Ui_DrawItemView) {
    uint32_t turn_at = ctx.ecx + 4;
    float turn = Read<float>(base, turn_at);
    WriteFloat(base, turn_at, turn * g_frame_share);
    __imp__sub_Ui_DrawItemView(ctx, base);
    WriteFloat(base, turn_at, turn);
}

// Some screens (the quests and objects among them) move their cursor with the left stick by adding a fixed amount every
// frame until it makes a whole step. That amount, a constant other code shares, is scaled only while such a screen runs.
namespace {
void RunWithScaledStickStep(void (*run)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base) {
    static bool scaled = false;  // one of these screens inside another must not scale it twice
    if (scaled) {
        run(ctx, base);
        return;
    }
    float step = Read<float>(base, SYM(Ui_StickStep));
    WriteFloat(base, SYM(Ui_StickStep), step * g_frame_share);
    scaled = true;
    run(ctx, base);
    scaled = false;
    WriteFloat(base, SYM(Ui_StickStep), step);
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_Ui_MenuStickA);
X86_FUNC(sub_Ui_MenuStickA) {
    RunWithScaledStickStep(__imp__sub_Ui_MenuStickA, ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Ui_MenuStickB);
X86_FUNC(sub_Ui_MenuStickB) {
    RunWithScaledStickStep(__imp__sub_Ui_MenuStickB, ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Ui_MenuStickC);
X86_FUNC(sub_Ui_MenuStickC) {
    RunWithScaledStickStep(__imp__sub_Ui_MenuStickC, ctx, base);
}

// The game's clock, once a frame: it advances the world by the time since the last call, but throws away a time of
// 10 ms or less (+28), which every frame is above 100 a second: the world would stand still. For limits above 60 that
// floor is lowered while it runs, so that the short frames count.
X86_EXTERN_FUNC(__imp__sub_Game_Clock);
X86_FUNC(sub_Game_Clock) {
    uint32_t clock = ctx.ecx, limit = app::Get().fps_cap;
    if (limit == 30 || limit == 60) {
        __imp__sub_Game_Clock(ctx, base);
        return;
    }
    float floor_ms = Read<float>(base, clock + 0x28);
    WriteFloat(base, clock + 0x28, 0.05f);
    __imp__sub_Game_Clock(ctx, base);
    WriteFloat(base, clock + 0x28, floor_ms);
}

// The game drops a move shorter than 0.1 unit in one frame. At high frame rates a step is shorter than that: the start
// of a fall (Bilbo stayed floating above about 120 frames a second) or a slow walk (with no limit a troll stood stuck).
// While something moves, the two minimums shrink with the square of the frame's time, as the first step of a fall does.
namespace {
struct ShortMovesKept {
    static inline bool active = false;  // one move inside another must not shrink them twice
    uint8_t* base;
    float min_move = 0.0f, min_move_sq = 0.0f;
    bool shrunk = false;
    ShortMovesKept(uint8_t* base, float frame) : base(base) {  // frame: its time, in seconds
        constexpr float kFrame = 1.0f / 60.0f;
        if (active || frame <= 0.0f || frame >= kFrame) return;
        const float scale = (frame / kFrame) * (frame / kFrame);
        min_move = Read<float>(base, SYM(Game_MinMove));
        min_move_sq = Read<float>(base, SYM(Game_MinMoveSq));
        WriteFloat(base, SYM(Game_MinMove), min_move * scale);
        WriteFloat(base, SYM(Game_MinMoveSq), min_move_sq * scale * scale);
        shrunk = active = true;
    }
    ~ShortMovesKept() {
        if (!shrunk) return;
        WriteFloat(base, SYM(Game_MinMove), min_move);
        WriteFloat(base, SYM(Game_MinMoveSq), min_move_sq);
        active = false;
    }
};
}  // namespace

// The moves with collision of the characters (enemies as well as Bilbo).
X86_EXTERN_FUNC(__imp__sub_Actor_Move);
X86_FUNC(sub_Actor_Move) {
    ShortMovesKept keep(base, g_frame_share / 30.0f);
    __imp__sub_Actor_Move(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Actor_GroundMove);
X86_FUNC(sub_Actor_GroundMove) {
    ShortMovesKept keep(base, g_frame_share / 30.0f);
    __imp__sub_Actor_GroundMove(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_Actor_SweepMove);
X86_FUNC(sub_Actor_SweepMove) {
    ShortMovesKept keep(base, g_frame_share / 30.0f);
    __imp__sub_Actor_SweepMove(ctx, base);
}

// A rope or vine, once a frame (arg: the frame's time). Its physics, its shrinking under Bilbo (a rope that falls away)
// and its regrowing all advance by a fixed 0.033 s every frame, whatever the frame's time: with no limit such a rope
// fell and came back in no time. A smaller step is no cure: the rope's fall is skipped for a step under 0.033 s
// (0xBE1C0), so it vanished without falling and never grew back. Each rope is advanced only once per console frame.
X86_EXTERN_FUNC(__imp__sub_Rope_Update);
X86_FUNC(sub_Rope_Update) {
    if (g_frame_share >= 1.0f) {
        __imp__sub_Rope_Update(ctx, base);
        return;
    }
    static std::vector<std::pair<uint32_t, float>> due;  // each rope and its console frames not yet run
    auto it = std::find_if(due.begin(), due.end(), [&](const auto& d) { return d.first == ctx.ecx; });
    if (it == due.end()) it = due.insert(due.end(), {ctx.ecx, 1.0f});
    it->second += g_frame_share;
    if (it->second < 1.0f) {
        ctx.esp += 8;  // not this frame: the return address and the argument
        return;
    }
    it->second = std::min(it->second - 1.0f, 1.0f);
    WriteFloat(base, ctx.esp + 4, 1.0f / 30.0f);  // the time of the console frame it advances by
    __imp__sub_Rope_Update(ctx, base);
}

// The effects are only advanced by a frame longer than 0.001 s: above 1000 frames a second most frames were dropped and
// they played in slow motion. For an update taking the frame's time (thiscall, one argument), a shorter frame is
// skipped and its time kept for that object, then given with the call that takes the total past the limit.
void AdvanceKeepingShortFrames(X86Context& ctx, uint8_t* base, GuestFunction advance,
                               std::vector<std::pair<uint32_t, float>>& kept) {
    constexpr float kMinStep = 0.001f;  // the game's limit
    const float frame = Read<float>(base, ctx.esp + 4);
    auto it = std::find_if(kept.begin(), kept.end(), [&](const auto& k) { return k.first == ctx.ecx; });
    if (frame <= 0.0f || (it == kept.end() && frame > kMinStep)) {
        advance(ctx, base);
        return;
    }
    const float total = frame + (it == kept.end() ? 0.0f : it->second);
    if (total <= kMinStep) {
        if (it == kept.end()) kept.push_back({ctx.ecx, total});
        else it->second = total;
        ctx.esp += 8;  // not this frame: the return address and the argument
        return;
    }
    if (it != kept.end()) kept.erase(it);
    WriteFloat(base, ctx.esp + 4, total);
    advance(ctx, base);
}

// A placed effect, once a frame: the blue aura over the save pedestals, among others.
X86_EXTERN_FUNC(__imp__sub_FxObject_Advance);
X86_FUNC(sub_FxObject_Advance) {
    static std::vector<std::pair<uint32_t, float>> kept;
    AdvanceKeepingShortFrames(ctx, base, __imp__sub_FxObject_Advance, kept);
}

// The interface's effects, once a frame: the sparkles when the bar over the hearts fills and a heart is gained.
X86_EXTERN_FUNC(__imp__sub_UiFx_Advance);
X86_FUNC(sub_UiFx_Advance) {
    static std::vector<std::pair<uint32_t, float>> kept;
    AdvanceKeepingShortFrames(ctx, base, __imp__sub_UiFx_Advance, kept);
}

// A walking character following its path, once a frame. When it turns with an animation (the troll of chapter 2,
// after the cutscene by the stone), the turn of this frame is dropped if it is under 0.01 radian: with no limit every
// frame's turn was under that, the troll never faced its way and walked on the spot. The two limits shrink with the
// frame's time.
X86_EXTERN_FUNC(__imp__sub_Npc_FollowPath);
X86_FUNC(sub_Npc_FollowPath) {
    if (g_frame_share >= 1.0f) {
        __imp__sub_Npc_FollowPath(ctx, base);
        return;
    }
    const float min_turn = Read<float>(base, SYM(Game_MinTurn));
    const float min_turn_neg = Read<float>(base, SYM(Game_MinTurnNeg));
    WriteFloat(base, SYM(Game_MinTurn), min_turn * g_frame_share);
    WriteFloat(base, SYM(Game_MinTurnNeg), min_turn_neg * g_frame_share);
    __imp__sub_Npc_FollowPath(ctx, base);
    WriteFloat(base, SYM(Game_MinTurn), min_turn);
    WriteFloat(base, SYM(Game_MinTurnNeg), min_turn_neg);
}

// Bilbo's gravity and movement, once a frame. Besides short moves, one thing there only works at the console's frame
// rate. After a mid-air attack he hangs for a moment, then is dropped: his speed is set to 14 frames' worth of gravity,
// so the shorter the frame, the slower he fell, and he glided for seconds. It is set from a 1/30 s frame instead.
// The game also reads his speed back from the distance he really covered, so the short moves are kept all along.
X86_EXTERN_FUNC(__imp__sub_Bilbo_UpdateMove);
X86_FUNC(sub_Bilbo_UpdateMove) {
    constexpr float kConsoleFrame = 1.0f / 30.0f;
    float frame = Read<float>(base, ctx.ecx + 0x7A0);  // this frame's time, in seconds
    if (frame <= 0.0f || frame >= kConsoleFrame) {
        __imp__sub_Bilbo_UpdateMove(ctx, base);
        return;
    }
    ShortMovesKept keep(base, frame);
    float drop = Read<float>(base, SYM(Game_AirAttackDrop));
    WriteFloat(base, SYM(Game_AirAttackDrop), drop * (kConsoleFrame / frame));
    __imp__sub_Bilbo_UpdateMove(ctx, base);
    WriteFloat(base, SYM(Game_AirAttackDrop), drop);
}

// Bilbo's jump, checked once a frame (the jump state's update): it counts him as landed when his height above the
// ground plus what he rises in this frame is only a few units. Above about 100 frames a second that is true as soon
// as he takes off, so he could not jump. For that test he rises as much as in a 1/60 s frame.
X86_EXTERN_FUNC(__imp__sub_Bilbo_UpdateJump);
X86_FUNC(sub_Bilbo_UpdateJump) {
    constexpr float kFrame = 1.0f / 60.0f;
    uint32_t bilbo = ctx.ecx;
    float frame = Read<float>(base, bilbo + 0x7A0);  // this frame's time, in seconds
    float rise = Read<float>(base, bilbo + 0x5D4);   // upward speed
    if (rise <= 0.0f || frame <= 0.0f || frame >= kFrame) {
        __imp__sub_Bilbo_UpdateJump(ctx, base);
        return;
    }
    float tested = rise * (kFrame / frame);
    WriteFloat(base, bilbo + 0x5D4, tested);
    __imp__sub_Bilbo_UpdateJump(ctx, base);
    if (Read<float>(base, bilbo + 0x5D4) == tested) WriteFloat(base, bilbo + 0x5D4, rise);
}

// Bilbo's movement along a ladder, once a frame. Each move also snaps him back against the ladder, and near the top
// of some ladders that snap presses him into the ledge. A step of 1/30 s is long enough to get him past it, a much
// shorter one is stopped whole by the collision: with no frame limit (some 470 frames a second) he could not climb
// down. He moves every frame, and only once the stick has been held down a moment without moving him is he moved as
// on the console for a short while, every 1/30 s, by the time gone by.
X86_EXTERN_FUNC(__imp__sub_Bilbo_LadderMove);
X86_FUNC(sub_Bilbo_LadderMove) {
    constexpr float kConsoleFrame = 1.0f / 30.0f;
    constexpr float kStuckAfter = 0.05f;  // seconds without moving
    constexpr float kConsoleFor = 0.25f;  // seconds of console steps, to get clear of the ledge
    static float stuck = 0.0f, console_left = 0.0f, waited = 0.0f;
    uint32_t bilbo = ctx.ecx;
    float frame = Read<float>(base, bilbo + 0x7A0);  // this frame's time, in seconds
    if (frame <= 0.0f || frame >= kConsoleFrame) {
        stuck = console_left = 0.0f;
        __imp__sub_Bilbo_LadderMove(ctx, base);
        return;
    }
    if (console_left > 0.0f) {
        console_left -= frame;
        waited += frame;
        if (waited < kConsoleFrame) {
            ctx.esp += 4;  // return without moving him
            return;
        }
        WriteFloat(base, bilbo + 0x7A0, waited);
        waited = 0.0f;
        __imp__sub_Bilbo_LadderMove(ctx, base);
        WriteFloat(base, bilbo + 0x7A0, frame);
        return;
    }
    const float x = Read<float>(base, bilbo + 0x14), y = Read<float>(base, bilbo + 0x18),
                z = Read<float>(base, bilbo + 0x1C);
    // only going down: going up, he stands still a moment between two rungs
    const bool pushed = Read<float>(base, bilbo + 0x4C4) < -0.3f;  // the stick, up and down
    __imp__sub_Bilbo_LadderMove(ctx, base);
    const bool moved = Read<float>(base, bilbo + 0x14) != x || Read<float>(base, bilbo + 0x18) != y ||
                       Read<float>(base, bilbo + 0x1C) != z;
    // +D8: what the move ran into. Standing still without it is the animation not having started to move him yet.
    const bool blocked = !moved && Read<uint32_t>(base, bilbo + 0xD8) != 0;
    stuck = pushed && blocked ? stuck + frame : 0.0f;
    if (stuck >= kStuckAfter) {
        stuck = waited = 0.0f;
        console_left = kConsoleFor;
    }
}

// The game finds a save again by rebuilding its name, "(slot)Chapter title", in the console's language, and the USA
// version only has the English titles: a save made in another language, or by the other version, is listed but cannot
// be loaded. When a slot already holds this chapter under another name, that name is used: it loads, and saving over
// it replaces it instead of leaving it beside a second copy.
namespace {

// The name in a save's SaveMeta.xbx (UTF-16, "Name=..."), in the game's 8-bit characters.
std::string ReadSaveTitle(const std::filesystem::path& folder) {
    std::ifstream file(folder / "SaveMeta.xbx", std::ios::binary);
    std::string line;
    char pair[2];
    while (file.read(pair, 2)) {
        const uint32_t c = static_cast<uint8_t>(pair[0]) | static_cast<uint32_t>(static_cast<uint8_t>(pair[1])) << 8;
        if (c == 0xFEFF) continue;
        if (c == '\r' || c == '\n') break;
        if (c > 0xFF) return {};
        line += static_cast<char>(c);
    }
    return line.rfind("Name=", 0) == 0 ? line.substr(5) : std::string();
}

// The name of the save holding this chapter in this slot, empty when `native` is one or when there is none. The save
// says which in its header: +0 is 1, +4 the chapter, +34 the slot.
std::string ExistingSaveName(const std::string& native, uint32_t chapter, uint32_t slot) {
    const std::string root = kernel::ResolvePath("U:\\", 0);
    if (root.empty()) return {};
    std::string other;
    std::error_code error;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::ifstream save(it->path() / "GameSlot.hbt", std::ios::binary);
        uint32_t header[14];
        if (!save.read(reinterpret_cast<char*>(header), sizeof(header))) continue;
        if (header[0] != 1 || header[1] != chapter || header[13] != slot) continue;
        const std::string name = ReadSaveTitle(it->path());
        if (name == native) return {};
        if (!name.empty()) other = name;
    }
    return other;
}

}  // namespace

// The name of a save: the chapter in eax, the slot (from 0) pushed; returns a 256 byte buffer of the game's.
X86_EXTERN_FUNC(__imp__sub_SaveName);
X86_FUNC(sub_SaveName) {
    const uint32_t chapter = ctx.eax, slot = Read<uint32_t>(base, ctx.esp + 4);
    __imp__sub_SaveName(ctx, base);
    char* name = reinterpret_cast<char*>(base + ctx.eax);
    const std::string other = ExistingSaveName(name, chapter, slot);
    if (other.empty() || other.size() >= 0x100) return;
    LOGI("Save slot %u: using the existing save's name, \"%s\"", slot + 1, other.c_str());
    std::memcpy(name, other.c_str(), other.size() + 1);
}
