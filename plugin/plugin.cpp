// Fallout 76 Movement 2.1 - an F4SE plugin for Fallout 4 1.11.240.
// Gives the player (and only the player) Fallout 76's movement speeds and eight-way holstered movement, and makes
// jumping cost Action Points.
// Nothing is saved. Found with the Fallout 4 decompilation (github.com/momusdigital/f4_decomp). Written with Claude.
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

struct VersionData {
    u32 dataVersion, pluginVersion; char name[256], author[256];
    u32 addressIndependence, structureIndependence, compatibleVersions[16], seVersionRequired, reservedNonBreaking, reservedBreaking;
    u8 reserved[512];
};
extern "C" __declspec(dllexport) VersionData F4SEPlugin_Version;
VersionData F4SEPlugin_Version = {1, 210, "Fallout 76 Movement", "Made with Claude", 0, 0, {0x010B0F00, 0}, 0, 0, 0, {0}};
struct F4SEInterface { u32 f4se, runtime, editor, isEditor; void* (*Query)(u32); u32 (*Handle)(); };
struct Message { const char* sender; u32 type, len; void* data; };
struct Messaging { u32 version; bool (*Register)(u32, const char*, void (*)(Message*)); };

static char g_dir[MAX_PATH];
static u8* g_game;
static u8* At(u64 a) { return g_game + (a - 0x140000000ull); }
static void Log(const char* f, ...)
{
    static bool first = true;
    char p[MAX_PATH + 32]; snprintf(p, sizeof p, "%sFallout76Movement.log", g_dir);
    FILE* o = fopen(p, first ? "w" : "a"); first = false;
    if (!o) return;
    va_list a; va_start(a, f); vfprintf(o, f, a); va_end(a); fputc('\n', o); fclose(o);
}

// The animations are made on the player's own PC by the converter that comes with the mod. Without them everything stays off:
// the game would move the character in directions it has no animations for.
static bool g_converted = true; static HMODULE g_self;
extern "C" __declspec(dllexport) bool Converted()
{
    wchar_t p[MAX_PATH + 64]; if (!GetModuleFileNameW(g_self, p, MAX_PATH)) return false;
    wchar_t* leaf = wcsrchr(p, L'\\'); if (!leaf) return false; ++leaf; size_t room = MAX_PATH + 64 - (leaf - p);
    wcsncpy(leaf, L"..\\..\\Fallout76Movement - Main.ba2", room); if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
    wcsncpy(leaf, L"Fallout76Movement.converted", room); FILE* f = _wfopen(p, L"r"); int format = 0; if (f) { if (fscanf(f, "%d", &format) != 1) format = 0; fclose(f); }
    return format == 2;                                     // the converter writes 2; it goes up when a new version needs new files
}

struct Form { void* vtable; u8 pad08[8]; u32 flags, id; u8 pad18[2], type, pad1B[5]; };
struct MoveType : Form { void* name; float speed[7][4]; float more[2]; };   // speed: left, right, forward, back, then turning
static_assert(sizeof(MoveType) == 0xA0, "layout");
struct Array { void** data; u32 capacity, pad; u32 size, pad2; };
static void* Player() { return *(void**)At(0x1432dd370); }

// ---- speeds, from Fallout 76's own movement types (walk, run, sprint) ----
struct Speed { u32 id; float side[2], forward[3], back[2]; };
static const Speed kSpeeds[] = {
    {0x0A02B9, { 92.55f, 330}, { 92.55f, 330, 500},     { 92.55f, 205}},   // no weapon
    {0x1A4C08, {100.76f, 320}, {100.76f, 320, 500},     {100.76f, 205}},   // guns, third person
    {0x0A0EE2, {100.76f, 320}, {100.76f, 320, 500},     {100.76f, 205}},   // pistols
    {0x0A0EE3, {100.76f, 300}, {100.76f, 300, 500},     {100.76f, 205}},   // big guns
    {0x0A0EE4, {100.76f, 300}, {100.76f, 300, 500},     {100.76f, 205}},   // launchers
    {0x0A0EE6, { 90, 310},     { 90, 310, 500},         { 90, 205}},       // one-handed melee
    {0x0A0EE5, { 90, 310},     { 90, 310, 500},         { 90, 205}},       // two-handed melee
    {0x1B19AE, { 90, 310},     { 90, 310, 500},         { 90, 205}},       // melee, third person
    {0x0048E8, {100.76f, 120}, {100.76f, 120, 350},     {100.76f, 120}},   // aiming (76 has no sprint here; Fallout 4's stays)
    {0x0A0BC2, { 80.1f, 280},  { 80.1f, 300, 350},      { 71.93f, 205}},   // attacking
    {0x03580D, { 80.1f, 330},  { 80.1f, 330, 500},      { 71.93f, 205}},   // plain
    {0x01ED65, {112.48f, 300}, {112.48f, 300, 497.06f}, {112.48f, 205}},   // power armor
    {0x10801C, {112.48f, 300}, {112.48f, 300, 497.06f}, {112.48f, 205}},
    {0x146FD1, {112.48f, 300}, {112.48f, 300, 497.06f}, {112.48f, 205}},
    {0x10801E, {112.48f, 300}, {112.48f, 300, 497.06f}, {112.48f, 205}},
    {0x1B19AD, {112.48f, 300}, {112.48f, 300, 497.06f}, {112.48f, 205}},
    {0x146FD2, {112.48f, 300}, {112.48f, 300, 463.75f}, {112.48f, 205}},
};
static const int kCount = sizeof kSpeeds / sizeof *kSpeeds;
static MoveType* g_from[kCount]; static MoveType g_to[kCount];
static volatile LONG g_speedsReady;

static MoveType* (*GetMoveType)(void* actor);
extern "C" __declspec(dllexport) MoveType* OnMoveType(void* actor)
{
    MoveType* t = GetMoveType(actor);
    if (t && g_speedsReady && actor == Player())
        for (int i = 0; i < kCount; ++i) if (g_from[i] == t) return &g_to[i];
    return t;
}

// ---- jumping costs Action Points ----
static void* g_ap; static float g_cost;
static thread_local int g_jumping;                          // 1: the player pressed jump, 2: and left the ground
static void (*DoJump)(void* actor, float height);
static void (*Leap)(void* controller, float height);
extern "C" __declspec(dllexport) void OnLeap(void* controller, float height) { if (g_jumping) g_jumping = 2; Leap(controller, height); }
extern "C" __declspec(dllexport) void OnJump(void* actor, float height)
{
    g_jumping = 1; DoJump(actor, height); bool left = g_jumping == 2; g_jumping = 0;
    if (!left || !g_ap || g_cost <= 0 || actor != Player()) return;
    void** owner = (void**)((u8*)actor + 0x58); void** table = *(void***)owner;
    float have = ((float (*)(void*, void*))table[1])(owner, g_ap), take = have < g_cost ? have : g_cost;
    if (take > 0) ((void (*)(void*, u32, void*, float))table[6])(owner, 2, g_ap, -take);
}

// ---- eight-way movement with the weapon away ----
// Fallout 4 turns the character to face the way it runs ("screen space" movement) whenever the weapon is away.
// Answering "no" to that question gives the camera-locked movement used with a weapon out, which is what Fallout 76 does.
static bool g_eight;
static bool (*ScreenSpace)(void* actor);
extern "C" __declspec(dllexport) bool OnScreenSpace(void* actor)
{
    if (!ScreenSpace(actor)) return false;
    if (!g_eight || actor != Player()) return true;
    u8* a = (u8*)actor;
    if (*(u32*)(a + 0x43C) >> 1 & 1) return true;           // the game asks for it by name
    if (*(u32*)(a + 0x130) & 0x400) return true;            // swimming has no sideways strokes here
    return false;
}
// Standing still, the camera circles the character and the over-the-shoulder point is turned by (camera angle - heading).
// The camera angle is a compass direction in screen space movement but already counts from the character without it,
// so taking the heading off again put the character on a different side of the screen for every direction it faced.
// It's also turned by where the body is drawn, which is a frame behind the heading, so the camera holds still while the
// body turns.
static float Wrap(float a) { while (a > 3.14159265f) a -= 6.28318531f; while (a < -3.14159265f) a += 6.28318531f; return a; }
static float Heading(void* actor) { return ((float (*)(void*))(*(void***)actor)[0x638 / 8])(actor); }
static bool Pivots(void* actor) { return ((bool (*)(void*))(*(void***)actor)[0x8A8 / 8])(actor); }
static bool Ours(void* actor) { return g_eight && actor == Player() && !OnScreenSpace(actor) && !Pivots(actor); }
extern "C" __declspec(dllexport) float OnShoulderHeading(void* actor)
{
    float heading = Heading(actor);
    if (!Ours(actor)) return heading;
    u8* body = ((u8* (*)(void*, bool))(*(void***)actor)[0x458 / 8])(actor, false); if (!body) return 0;
    float* turn = (float*)(body + 0x70), behind = Wrap(-atan2f(turn[1], turn[0]) - heading);
    return fabsf(behind) < 0.8f ? behind : 0;
}

// ---- turning to where the camera looks when you start walking ----
// Fallout 4 does it in a single frame. Fallout 76 keeps the camera still and turns the body there in about 0.3 seconds.
// The camera's free look stays on until the body has caught up, and gives back each frame what the body turned.
static bool g_turning, g_smooth = true; static float g_left, g_rate, g_turnRate; static u64 g_when; static volatile bool g_catching;
static void (*FreeLook)(u8* state, u8 want, u8 current);
static void (*AddHeading)(void* actor, float by);
static float Seconds() { static u64 f; if (!f) QueryPerformanceFrequency((LARGE_INTEGER*)&f); u64 n; QueryPerformanceCounter((LARGE_INTEGER*)&n); float t = (float)(n - g_when) / (float)f; g_when = n; return t; }
extern "C" __declspec(dllexport) float TurnStep(float left, float seconds)
{
    float size = fabsf(left), rate = size * 16; if (rate > 13) rate = 13; if (rate < 3) rate = 3;
    float by = rate * seconds; if (by > size) by = size;
    return left < 0 ? -by : by;
}
// With the weapon away and the camera well round to the side or behind, Fallout 4's own turning animations do this better: a step
// round into a walk or run, picked and corrected by the game to end at the right angle. It plays them when the way you want to
// face is far from the way you face, which never happens in eight-way movement, so ask for one. If it has none, the turn below is used.
static float Clock() { static u64 f; if (!f) QueryPerformanceFrequency((LARGE_INTEGER*)&f); u64 n; QueryPerformanceCounter((LARGE_INTEGER*)&n); return (float)((double)(n % (f * 3600)) / (double)f); }
struct alignas(16) Input { float way[4], turn[4], speed, pad[3], face[4]; };    // where to go from the body, turning speed, speed, where to face
static float* g_switch;                                     // the plugin file's own global: 1 keeps the game's turning animations away from the player
static bool g_clips; static volatile bool g_ask, g_step;    // ask: this frame's walk could start with one; step: one is playing
static float g_askFace, g_askWay, g_stepFrom, g_stepHeading, g_stepAt, g_stepEnd = -10;
static bool (*Play)(u8* agent, bool playing, Input* before, Input* now, float angle, bool change);
extern "C" __declspec(dllexport) bool OnPlay(u8* agent, bool playing, Input* before, Input* now, float angle, bool change)
{
    bool ask = g_ask; g_ask = false;
    if (!ask || playing || !g_switch || now->speed < 5) return Play(agent, playing, before, now, angle, change);
    Input in = *now; in.way[2] = g_askWay; in.face[2] = g_askFace; float from = Heading(Player());
    *g_switch = 0; bool played = Play(agent, playing, before, &in, Wrap(g_askFace - from), true); *g_switch = 1;
    if (!played) return false;
    *(float*)(agent + 0x4C) = g_askFace;                    // the game turns on towards this while the animation plays
    g_stepFrom = g_stepHeading = from; g_stepAt = Clock(); g_step = true; return true;
}
extern "C" __declspec(dllexport) void OnFaceCamera(void* actor, float by)
{
    by = Wrap(by);
    if (!g_smooth || fabsf(by) < 0.01f || !Ours(actor)) { AddHeading(actor, by); return; }
    float t = Seconds(); if (t > 0.05f) t = t > 0.25f ? 1 / 60.f : 0.05f;
    float was = Heading(actor); AddHeading(actor, TurnStep(by, t)); float turned = Wrap(Heading(actor) - was);
    if (fabsf(turned) < 1e-5f && t > 1e-4f) {               // not allowed to turn right now
        float over = Clock() - g_stepEnd; if (over >= 0 && over < 1) { g_left = by; g_turning = true; }     // the end of a turning animation: wait for it
        return;                                             // otherwise the game's own way
    }
    g_left = by - turned; g_turning = true; if (t > 1e-4f) g_rate = turned / t;
}
// While the body catches up, Fallout 76 already runs you to where the camera points: the legs go backwards, then sideways,
// then forwards as the body comes round. Fallout 4 runs you where the body points, so turn that by the camera's angle
// (the game does the same sum itself for actors that pivot to the camera).
static void (*Controls)(void* self, u32 who, u8* out);
extern "C" __declspec(dllexport) void OnControls(void* self, u32 who, u8* out)
{
    static bool fresh; static float since;                  // fresh: this walk started from standing, and the turn may not have begun yet
    Controls(self, who, out);
    void* p = Player(); u8* camera = *(u8**)At(0x1430e6e58), *state = camera ? *(u8**)(camera + 0x28) : 0;
    if (!p || !out || who != ((Form*)p)->id) return;
    g_ask = false; float look = state ? *(float*)(state + 0xC0) : 0; Input* o = (Input*)out;
    if (!(o->speed > 0)) { fresh = true; since = -1; g_step = false; return; }
    if (g_step && state) { o->face[2] = Wrap(g_stepHeading + look); o->turn[2] = 0; fresh = false; since = Clock(); return; }
    if (since < 0) since = Clock();
    float gone = Clock() - since;
    if (g_catching || gone < 0 || gone > 0.15f) fresh = false;
    if (!state || *(u32*)(state + 0x20) != 8 || !state[0x128] || !(g_catching || fresh) || !g_smooth || !Ours(p)) return;
    if (fresh && g_clips && fabsf(look) > 0.87f && fabsf(o->way[2]) < 0.9f && ScreenSpace(p)) { g_ask = true; g_askFace = Wrap(Heading(p) + look); g_askWay = o->way[2]; }
    o->way[2] = Wrap(o->way[2] + look);
}
// The lean into a turn follows how fast the body turns. The game leaves this turn out, and smooths over 1.5 seconds, which is
// far too slow for it, so it's added after the smoothing.
static void (*PollTurn)(u8* channel, bool update);
extern "C" __declspec(dllexport) void OnPollTurn(u8* channel, bool update)
{
    static float lean, last = -1;
    PollTurn(channel, update);
    if (*(void**)(channel + 0x40) != Player() || !Player()) return;
    float now = Clock(), t = now - last; last = now; if (t < 0 || t > 0.1f) t = 0.016f;
    float to = -57.29578f * g_turnRate; if (to > 360) to = 360; if (to < -360) to = -360;
    float k = t / (fabsf(to) > fabsf(lean) ? 0.05f : 0.1f); lean += (to - lean) * (k > 1 ? 1 : k);
    if (fabsf(lean) > 1) *(float*)(channel + 0x18) += lean;
}
// ---- the right model after loading ----
// A fresh start puts the player back in first person but leaves the camera where it was, so third person shows the
// first person arms and no body until you change view. Fallout 4 does this without any mods. Ask for the body again.
static void MatchModel(u8* state)
{
    static int wrong; static bool said; void* p = Player();
    if (!p || *(u32*)(state + 0x20) != 8 || state[0x12A]) { wrong = 0; return; }
    void** v = *(void***)p; void* (*get)(void*, bool) = (void* (*)(void*, bool))v[0x458 / 8];
    if (((bool (*)(void*))v[0x470 / 8])(p) || !get(p, true) || !get(p, false)) { wrong = 0; return; }   // right already, or still loading
    if (++wrong < 5) return;
    wrong = 0; state[0x12A] = 1;                            // what the game sets itself when you switch to third person
    if (!said) { said = true; Log("The game was showing the first person arms in third person after loading; put right."); }
}
extern "C" __declspec(dllexport) void OnFreeLook(u8* state, u8 want, u8 current)
{
    float* look = (float*)(state + 0xC0); bool compass = state[0x12F], free = state[0x128]; void* p = Player();
    if (g_step && current && p) {                           // the animation turns the body: keep the camera where it is
        float h = Heading(p), t = Clock() - g_stepAt; *look = Wrap(*look - Wrap(h - g_stepHeading)); g_stepHeading = h;
        bool there = t > 0.1f && fabsf(*look) < 0.05f, stuck = t > 0.35f && fabsf(Wrap(h - g_stepFrom)) < 0.05f;
        if (there || stuck || t < 0 || t > 1.8f || *(u32*)(state + 0x20) != 8 || !Ours(p)) { g_step = false; g_stepEnd = Clock(); }
        else { g_turning = g_catching = false; g_rate = g_turnRate = 0; MatchModel(state); return; }      // the game would end free look now, as you're moving
    }
    g_turning = false; g_rate = 0; FreeLook(state, want, current);
    if (current) { g_catching = g_turning; g_turnRate = g_rate; }
    if (g_turning) { *look = g_left; state[0x128] = 1; }
    else if (g_eight && free && state[0x128] && compass != (bool)state[0x12F] && Player() && !Pivots(Player()))
        *look = Wrap(*look + (compass ? -Heading(Player()) : Heading(Player())));   // e.g. out of the water: a compass angle becomes one from the body
    if (current) MatchModel(state);
}

// ---- finding the game's records ----
static Form* FindForm(void* vtable, u32 id)
{
    u8* handler = *(u8**)At(0x1430e7100); if (!handler) return 0;
    Array* lists = (Array*)(handler + 0x68);
    for (int i = 1; i < 159; ++i) {
        Array& a = lists[i]; if (!a.size || a.size > 1000000 || !a.data || !a.data[0]) continue;
        if (vtable && ((Form*)a.data[0])->vtable != vtable) continue;
        for (u32 k = 0; k < a.size; ++k) { Form* f = (Form*)a.data[k]; if (f && f->id == id) return f; }
    }
    return 0;
}
static bool Ini(const char* key, int def) { char p[MAX_PATH + 32]; snprintf(p, sizeof p, "%sFallout76Movement.ini", g_dir); return GetPrivateProfileIntA("Main", key, def, p) != 0; }
static float IniF(const char* key, float def)
{
    char p[MAX_PATH + 32], b[32]; snprintf(p, sizeof p, "%sFallout76Movement.ini", g_dir);
    if (!GetPrivateProfileStringA("Main", key, "", b, sizeof b, p)) return def;
    char* e; float v = strtof(b, &e); return e == b || !(v >= 0 && v <= 1000) ? def : v;
}
static float* FindSwitch()
{
    u8* handler = *(u8**)At(0x1430e7100); if (!handler) return 0;
    Array* lists = (Array*)(handler + 0x68);
    for (int i = 1; i < 159; ++i) {
        Array& a = lists[i]; if (!a.size || a.size > 1000000 || !a.data || !a.data[0] || ((Form*)a.data[0])->vtable != At(0x1424b35f8)) continue;
        for (u32 k = 0; k < a.size; ++k) {
            u8* f = (u8*)a.data[k]; if (!f || (((Form*)f)->id & 0xFFF) != 0x800) continue;
            char* n = *(char**)(f + 0x20); if (!n || IsBadReadPtr(n, 48)) continue;
            if (!strncmp(n, "F76EightWay", 12) || !strncmp(n + 0x18, "F76EightWay", 12)) return (float*)(f + 0x30);
        }
    }
    return 0;
}
extern "C" __declspec(dllexport) void OnMessage(Message* m)
{
    if (m->type == 10 && !m->data) return;
    if ((m->type == 3 || m->type == 10) && GetMoveType) {   // the data has loaded, or a save has
        if (!g_switch) g_switch = FindSwitch();
        bool want = g_converted && Ini("bEightWay", 1), had = g_eight;
        g_step = g_ask = false; g_clips = Ini("bTurnAnimations", 1); g_eight = want && g_switch; if (g_switch) *g_switch = want ? 1.0f : 0.0f;
        if (m->type == 10 && want && !g_switch) Log("Fallout76Movement.esp isn't on, so holstered movement stays as Fallout 4's.");
        else if (g_eight && !had) Log("Eight-way movement with your weapon away is on.");
    }
    if (m->type != 10 || !m->data || !GetMoveType || !g_converted) return;  // the game's data has loaded
    if (Ini("bSpeeds", 1) && !g_speedsReady) {
        int n = 0;
        for (int i = 0; i < kCount; ++i) {
            const Speed& s = kSpeeds[i]; MoveType* t = (MoveType*)FindForm(At(0x1424d17b0), s.id);
            if (!t) { Log("Movement type %06X wasn't found, so it keeps its speed.", s.id); continue; }
            memcpy((void*)&g_to[i], (void*)t, sizeof *t); MoveType& c = g_to[i];
            c.speed[0][1] = c.speed[1][1] = s.side[0]; c.speed[0][2] = c.speed[1][2] = s.side[1];
            for (int k = 0; k < 3; ++k) c.speed[2][k + 1] = s.forward[k];
            c.speed[3][1] = s.back[0]; c.speed[3][2] = s.back[1];
            g_from[i] = t; ++n;
        }
        InterlockedExchange(&g_speedsReady, 1);
        Log("Fallout 76 speeds are on for the player: %d of %d movement types.", n, kCount);
    }
    g_cost = Ini("bJumpCost", 1) ? IniF("fJumpCost", 10) : 0;
    if (g_cost > 0) {
        g_ap = FindForm(0, 0x2D5);
        if (g_ap) Log("Jumping costs %.0f Action Points.", g_cost); else Log("Action Points weren't found, so jumping stays free.");
    }
}

// ---- hooks: each one replaces a single call, and only if that call is exactly where it should be ----
static u8* g_near;
static bool Near()
{
    u64 base = (u64)g_game & ~0xffffull;
    for (u64 d = 0x3000000; d < 0x70000000 && !g_near; d += 0x10000)
        for (int s = 0; s < 2 && !g_near; ++s) g_near = (u8*)VirtualAlloc((void*)(s ? base - d : base + 0x4000000 + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    return g_near != 0;
}
static bool Calls(u64 at, u64 target) { u8* p = At(at); int r; memcpy(&r, p + 1, 4); return *p == 0xE8 && p + 5 + r == At(target); }
static u8* Bridge(void* to) { u8* p = g_near; p[0] = 0xFF; p[1] = 0x25; memset(p + 2, 0, 4); memcpy(p + 6, &to, 8); g_near += 16; return p; }
static void Redirect(u64 at, u8* bridge)
{
    u8* p = At(at); int r = (int)(bridge - (p + 5)); DWORD old;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old); memcpy(p + 1, &r, 4); VirtualProtect(p, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 5);
}
static void* Detour(u8* p, void* to)                       // the first 9 bytes are whole instructions that can be moved; they're kept so the original can still be called
{
    u8* o = g_near; g_near += 32; memcpy(o, p, 9); u8* back = p + 9; o[9] = 0xFF; o[10] = 0x25; memset(o + 11, 0, 4); memcpy(o + 15, &back, 8);
    u8* t = Bridge(to); u8 j[9] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90}; int r = (int)(t - (p + 5)); memcpy(j + 1, &r, 4); DWORD old;
    VirtualProtect(p, 9, PAGE_EXECUTE_READWRITE, &old); memcpy(p, j, 9); VirtualProtect(p, 9, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 9);
    return o;
}
static bool Slot(u64 slot, u64 was, void* to)                // one entry in a table of functions
{
    void** p = (void**)At(slot); if (*p != At(was)) return false; DWORD old;
    VirtualProtect(p, 8, PAGE_READWRITE, &old); *p = to; VirtualProtect(p, 8, old, &old); return true;
}
extern "C" __declspec(dllexport) bool Setup(u8* game)
{
    g_game = game;
    static const u64 kMove[] = {0x140c7072b, 0x140ca5c21, 0x140ca5e20, 0x140ca5ed2, 0x140cb1c51, 0x140cb2199};
    const u64 kJump = 0x140ddfa6c, kLeap = 0x140c5cca5;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(game + ((IMAGE_DOS_HEADER*)game)->e_lfanew);
    bool ok = nt->OptionalHeader.SizeOfImage > 0x3400000;
    for (u64 a : kMove) ok = ok && Calls(a, 0x140ca5c90);
    ok = ok && Calls(kJump, 0x140c5cad0) && Calls(kLeap, 0x1418955b0);
    static const u8 kStart[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9};
    const u64 kScreen = 0x140c9d310;
    ok = ok && !memcmp(At(kScreen), kStart, sizeof kStart) && Near();
    if (!ok) { Log("This isn't the version of Fallout 4 this was made for (1.11.240), or another mod changed the same places, so speeds and jump cost are off."); return false; }
    GetMoveType = (MoveType* (*)(void*))At(0x140ca5c90); DoJump = (void (*)(void*, float))At(0x140c5cad0); Leap = (void (*)(void*, float))At(0x1418955b0);
    u8* b = Bridge((void*)OnMoveType); for (u64 a : kMove) Redirect(a, b);
    Redirect(kJump, Bridge((void*)OnJump)); Redirect(kLeap, Bridge((void*)OnLeap));
    ScreenSpace = (bool (*)(void*))Detour(At(kScreen), (void*)OnScreenSpace);
    {   // mov rax, [rcx] / call [rax+638h]: the heading the shoulder point is turned by
        static const u8 kCall[] = {0x48, 0x8B, 0x01, 0xFF, 0x90, 0x38, 0x06, 0x00, 0x00};
        u8* p = At(0x14102d05a);
        if (memcmp(p, kCall, 9)) Log("The camera code isn't where it should be, so the character may change sides while standing still.");
        else {
            u8* t = Bridge((void*)OnShoulderHeading); p += 3; u8 j[6] = {0xE8, 0, 0, 0, 0, 0x90}; int r = (int)(t - (p + 5)); memcpy(j + 1, &r, 4); DWORD old;
            VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old); memcpy(p, j, 6); VirtualProtect(p, 6, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 6);
        }
    }
    {   // the free look switch, and the turn inside it
        static const u8 kStart2[] = {0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0x5C, 0x24, 0x48};
        u8* p = At(0x14102dda0);
        if (memcmp(p, kStart2, 9) || !Calls(0x14102deed, 0x140c5b630)) Log("The free look code isn't where it should be, so the turn into a walk stays instant.");
        else {
            AddHeading = (void (*)(void*, float))At(0x140c5b630); Redirect(0x14102deed, Bridge((void*)OnFaceCamera));
            FreeLook = (void (*)(u8*, u8, u8))Detour(p, (void*)OnFreeLook);
            Controls = (void (*)(void*, u32, u8*))At(0x140ddc9a0); PollTurn = (void (*)(u8*, bool))At(0x140cc3c50);
            if (!Slot(0x142571aa8, 0x140ddc9a0, (void*)OnControls)) Log("The movement controls aren't where they should be, so you start walking where the body points.");
            if (!Slot(0x142569460, 0x140cc3c50, (void*)OnPollTurn)) Log("The turning speed isn't where it should be, so there's no lean into a turn from standing.");
        }
    }
    if (!Calls(0x1403e71d2, 0x1403e7920)) Log("The turning animations aren't where they should be, so the plain turn is used.");
    else { Play = (bool (*)(u8*, bool, Input*, Input*, float, bool))At(0x1403e7920); Redirect(0x1403e71d2, Bridge((void*)OnPlay)); }
    Log("Ready.");
    return true;
}
extern "C" __declspec(dllexport) bool F4SEPlugin_Load(const F4SEInterface* f4se)
{
    if (f4se->isEditor) return false;
    g_converted = Converted();
    if (!g_converted) {
        Log("The animations haven't been converted yet (or were made by an older version), so the mod is off.");
        MessageBoxA(0, "Fallout 76 Movement needs its animations made first, from your own copy of Fallout 76.\n\nClose the game, open this mod's folder, and run:\n    Tools\\Fallout 76 Movement Converter\\Convert.exe\n\nUntil then your movement stays as it is in Fallout 4.", "Fallout 76 Movement", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
    }
    Messaging* m = (Messaging*)f4se->Query(1);
    if (Setup((u8*)GetModuleHandleA(0)) && m) m->Register(f4se->Handle(), "F4SE", OnMessage);
    return true;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void*)
{
    if (why == DLL_PROCESS_ATTACH) { g_self = h; GetModuleFileNameA(h, g_dir, MAX_PATH); char* s = strrchr(g_dir, '\\'); if (s) s[1] = 0; }
    return TRUE;
}
