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
#include <initializer_list>
#include <iterator>

#include "app/app.h"
#include "core/log.h"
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

// The ladybirds take one step a call, turning at random: they are updated only as often as on the console.
X86_EXTERN_FUNC(__imp__sub_Ui_UpdateLadybirds);
X86_FUNC(sub_Ui_UpdateLadybirds) {
    static float due = 0.0f;  // console frames not yet given to them
    due += g_frame_share;
    if (due < 1.0f) {
        ctx.esp += 4;  // return without doing anything
        return;
    }
    due -= 1.0f;
    __imp__sub_Ui_UpdateLadybirds(ctx, base);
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

// Bilbo's gravity and movement, once a frame. Two things there only work at the console's frame rate.
// After a mid-air attack he hangs for a moment, then is dropped: his speed is set to 14 frames' worth of gravity,
// so the shorter the frame, the slower he fell, and he glided for seconds. It is set from a 1/30 s frame instead.
// The game also drops a move shorter than 0.1 unit and then reads his speed back from the distance he really covered.
// Above about 120 frames a second the start of a fall is shorter than that, and he stayed floating. While it runs, the
// two minimums shrink with the square of the frame's time, as the first step of a fall does.
X86_EXTERN_FUNC(__imp__sub_Bilbo_UpdateMove);
X86_FUNC(sub_Bilbo_UpdateMove) {
    constexpr float kConsoleFrame = 1.0f / 30.0f, kFrame = 1.0f / 60.0f;
    float frame = Read<float>(base, ctx.ecx + 0x7A0);  // this frame's time, in seconds
    if (frame <= 0.0f || frame >= kConsoleFrame) {
        __imp__sub_Bilbo_UpdateMove(ctx, base);
        return;
    }
    float scale = frame < kFrame ? (frame / kFrame) * (frame / kFrame) : 1.0f;
    float drop = Read<float>(base, SYM(Game_AirAttackDrop));
    float min_move = Read<float>(base, SYM(Game_MinMove));
    float min_move_sq = Read<float>(base, SYM(Game_MinMoveSq));
    WriteFloat(base, SYM(Game_AirAttackDrop), drop * (kConsoleFrame / frame));
    WriteFloat(base, SYM(Game_MinMove), min_move * scale);
    WriteFloat(base, SYM(Game_MinMoveSq), min_move_sq * scale * scale);
    __imp__sub_Bilbo_UpdateMove(ctx, base);
    WriteFloat(base, SYM(Game_AirAttackDrop), drop);
    WriteFloat(base, SYM(Game_MinMove), min_move);
    WriteFloat(base, SYM(Game_MinMoveSq), min_move_sq);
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
