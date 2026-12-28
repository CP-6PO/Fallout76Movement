// Nothing of the original is moved or removed: new nodes go on the end of the file, and a few links are pointed at them.
#include "graphs.h"
#include "motion.h"

typedef vector<pair<u32, u32>> Links;                                           // from, to
struct File {                                                                   // a behaviour file as a list of objects
    Bytes d; size_t at = 0, classes = 0, heads = 0; u32 size = 0; map<u32, u32> local, global; map<u32, string> kind; vector<u32> objects;
    struct Fix { u32 at, section, to; }; vector<pair<u32, u32>> L; vector<Fix> G, V;
    explicit File(const Bytes& b) : d(b)
    {
        heads = 64 + get<u16>(d, 0x3e); size_t data = 0; for (int i = 0; i < 3; ++i) { string n = text_at(d, heads + 64 * i); if (n == "__data__") data = heads + 64 * i; if (n == "__classnames__") classes = get<u32>(d, heads + 64 * i + 20); }
        need(data && classes, "sections"); at = get<u32>(d, data + 20); u32 o[5]; for (int i = 0; i < 5; ++i) o[i] = get<u32>(d, data + 24 + 4 * i); size = o[0];
        for (size_t p = at + o[0]; p < at + o[1]; p += 8) { u32 u = get<u32>(d, p), v = get<u32>(d, p + 4); if (u != ~0u) { L.push_back({u, v}); local[u] = v; } }
        for (size_t p = at + o[1]; p < at + o[2]; p += 12) { Fix f = get<Fix>(d, p); if (f.at != ~0u) { G.push_back(f); global[f.at] = f.to; } }
        for (size_t p = at + o[2]; p + 11 < std::min((size_t)at + o[3], d.size()); p += 12) { Fix f = get<Fix>(d, p); if (f.at != ~0u) { V.push_back(f); kind[f.at] = text_at(d, classes + f.to); } }
        for (auto& k : kind) objects.push_back(k.first);
    }
    u32 end(u32 o) const { auto i = kind.upper_bound(o); return i == kind.end() ? size : i->first; }
    template <class T> T u(u32 o) const { return get<T>(d, at + o); }
    string text(u32 o) const { return text_at(d, at + local.at(o)); }
    string name(u32 o) const { return local.count(o + 0x38) && kind.at(o) != "hkbVariableBindingSet" && !starts(kind.at(o), "hkbBehaviorGraph") && kind.at(o) != "hkbVariableValueSet" ? text(o + 0x38) : ""; }
    Bytes blob(u32 o) const { return cut(d, at + o, at + end(o)); }
    Links locals(u32 o) const { Links r; for (auto i = local.lower_bound(o); i != local.end() && i->first < end(o); ++i) r.push_back({i->first - o, i->second - o}); return r; }
    Links globals(u32 o) const { Links r; for (auto i = global.lower_bound(o); i != global.end() && i->first < end(o); ++i) r.push_back({i->first - o, i->second}); return r; }
    vector<u32> find(const string& k, const string& n) const { vector<u32> r; for (u32 o : objects) if (kind.at(o) == k && name(o) == n) r.push_back(o); return r; }
    u32 one(const string& k, const string& n) const { auto r = find(k, n); need(r.size() == 1, "a graph node that isn't there once"); return r[0]; }
    u32 state(const string& n) const { vector<u32> r; for (u32 o : objects) if (kind.at(o) == "hkbStateMachineStateInfo" && local.count(o + 0x60) && text(o + 0x60) == n) r.push_back(o); need(!r.empty(), "a graph state that isn't there"); return r[0]; }
    vector<string> strings(int which) const                                     // 0: events, 2: variables
    {
        for (u32 o : objects) if (kind.at(o) == "hkbBehaviorGraphStringData") { vector<string> r; u32 f = o + 0x10 + 16 * which; int n = u<int>(f + 8); for (int i = 0; i < n; ++i) r.push_back(text(local.at(f) + 8 * i)); return r; }
        throw std::logic_error("no names in a graph");
    }
};
static u32 in(const Links& l, u32 at) { for (auto& x : l) if (x.first == at) return x.second; throw std::logic_error("a link that isn't there"); }
static Bytes title(const string& n) { return pad_to(n + '\0', 16); }

struct Editor {
    File g; Bytes b, extra; vector<pair<u32, u32>> L; vector<File::Fix> G, V; map<u32, pair<u32, u32>> kinds;
    explicit Editor(const Bytes& d) : g(d), b(cut(g.d, g.at, g.at + g.size)), L(g.L), G(g.G), V(g.V) { for (auto& v : V) kinds[v.at] = {v.section, v.to}; }
    u32 add(const Bytes& blob, pair<u32, u32> kind, const Links& local, const Links& global)
    {
        b = pad_to(b, 16); u32 o = (u32)b.size(); b = pad_to(b + blob, 16); for (auto& x : local) L.push_back({o + x.first, o + x.second}); for (auto& x : global) G.push_back({o + x.first, 2, x.second});
        V.push_back({o, kind.first, kind.second}); kinds[o] = kind; return o;
    }
    u32 add(const Bytes& blob, u32 like, const Links& local, const Links& global) { return add(blob, kinds.at(like), local, global); }
    pair<u32, u32> new_class(u32 sign, const string& n)
    {
        Bytes old = names(); need(!old.empty() && old.back() == '\0', "class names"); u32 o = (u32)(old.size() + extra.size() + 5); extra += raw(sign) + '\x09' + n + '\0'; return {0, o};
    }
    Bytes names() const { size_t s = get<u32>(g.d, g.heads + 20), z = get<u32>(g.d, g.heads + 24); Bytes n = cut(g.d, s, s + z); while (!n.empty() && n.back() == '\xff') n.pop_back(); return n; }
    u32 bind(u32 like, u32 variable) { Bytes x = g.blob(like); set_at(x, in(g.locals(like), 0x10) + 0x1c, variable); return add(x, like, g.locals(like), g.globals(like)); }
    u32 clip(u32 like, const string& name, const string& file, float speed = -1, u32 binding = 0, u32 triggers = 0)
    {
        Bytes x = g.blob(like).substr(0, 0x160), n = title(name); if (speed >= 0) set_at(x, 0xb0, speed); Links gl;
        if (binding) gl.push_back({0x10, binding});
        for (auto& k : g.globals(like)) if (k.first != 0x10 && k.first != 0x98) gl.push_back(k);
        if (triggers) gl.push_back({0x98, triggers});
        std::sort(gl.begin(), gl.end()); return add(x + n + file + '\0', like, {{0x38, 0x160}, {0x90, 0x160 + (u32)n.size()}}, gl);
    }
    u32 child(u32 like, u32 node, float weight) { Bytes x = g.blob(like); set_at(x, 0x40, weight); return add(x, like, g.locals(like), {{0x30, node}}); }
    u32 blender(u32 like, const string& name, const vector<u32>& kids, u32 binding, u16 flags)
    {
        Bytes x = g.blob(like).substr(0, 0xe0), n = title(name); u32 c = (u32)kids.size(), a = 0xe0 + (u32)n.size(); set_at<short>(x, 0x98, -1); set_at(x, 0x9a, flags); set_at(x, 0xa8, c); set_at(x, 0xac, c | 0x80000000); set_at(x, 0x8c, 0.f);
        Links gl; if (binding) gl.push_back({0x10, binding}); for (u32 i = 0; i < c; ++i) gl.push_back({a + 8 * i, kids[i]}); return add(x + n + zeros(8 * c), like, {{0x38, 0xe0}, {0xa0, a}}, gl);
    }
    void repoint(u32 at, u32 from, u32 to) { int n = 0; for (auto& x : G) if (x.at == at && x.to == from) { x.to = to; ++n; } need(n == 1, "a link that isn't there once"); }
    Bytes save()
    {
        b = pad_to(b, 16); Bytes l, gl, v; for (auto& x : L) l += raw(x.first) + raw(x.second); for (auto& x : G) gl += raw(x); for (auto& x : V) v += raw(x); l = pad_to(l, 16, '\xff'); gl = pad_to(gl, 16, '\xff'); v = pad_to(v, 16, '\xff');
        u32 at = (u32)g.at, n = (u32)b.size(); Bytes h = g.d.substr(0, at); size_t c = g.heads;
        if (!extra.empty()) {
            size_t s = get<u32>(h, c + 20), z = get<u32>(h, c + 24); Bytes x = pad_to(names() + extra, 16, '\xff'); u32 more = (u32)(x.size() - z); h = h.substr(0, s) + x + h.substr(s + z);
            for (int i = 0; i < 6; ++i) set_at(h, c + 24 + 4 * i, (u32)x.size()); set_at(h, c + 64 + 20, get<u32>(h, c + 64 + 20) + more); at += more;
        }
        u32 e = n + (u32)(l.size() + gl.size() + v.size()), k = 0; size_t data = 0; for (int i = 0; i < 3; ++i) if (text_at(h, c + 64 * i) == "__data__") data = c + 64 * i + 20;
        for (u32 x : {at, n, n + (u32)l.size(), n + (u32)(l.size() + gl.size()), e, e, e}) set_at(h, data + 4 * k++, x);
        return h + b + l + gl + v;
    }
    // 76 leaves a landing a tenth of a second before its end; Fallout 4's own cut is timed for its shorter clip.
    u32 late(u32 like) { Bytes x = g.blob(like); need(x.size() == 64 && get<int>(x, 0x18) == 1, "a landing's trigger"); set_at(x, 0x20, -.1f); x[0x38] = 1; return add(x, like, g.locals(like), g.globals(like)); }
    void ease_in(const string& n) { u32 t = g.one("hkbBlendingTransitionEffect", n); need(get<float>(b, t + 0xa8) == 0, "a jump that already blends"); set_at(b, t + 0xa8, .1f); }     // into a jump, instead of switching on the spot
};
static u32 index_of(const vector<string>& v, const string& n) { auto i = std::find(v.begin(), v.end(), n); need(i != v.end(), "a graph variable that isn't there"); return (u32)(i - v.begin()); }

// ---- movement with the weapon away ----
static Bytes movement(const Bytes& mt, const Bytes& melee)
{
    Editor e(mt); const File& g = e.g; auto vars = g.strings(2); auto var = [&](const string& n) { return index_of(vars, n); };
    const u32 BL = g.one("hkbBlenderGenerator", "RunTurnDeltaBlend"), CL = g.one("hkbClipGenerator", "RunForward"), SL = g.one("hkbManualSelectorGenerator", "MTIdles Selector"), CH = 36896; need(g.kind.count(CH) && g.kind.at(CH) == "hkbBlenderGeneratorChild", "a blend's child");
    const u32 BB = g.global.at(BL + 0x10), CB = g.global.at(CL + 0x10), SB = g.global.at(SL + 0x10); const string folder = "Animations\\MT\\Neutral\\";
    auto selector = [&](const string& name, u32 others, u32 player) {           // the game's own switch on whether this is the player
        Bytes n = title(name); u32 a = 0xd0 + (u32)n.size(), v = e.bind(SB, var("iIsPlayer")); return e.add(g.blob(SL).substr(0, 0xd0) + n + zeros(16), SL, {{0x38, 0xd0}, {0x88, a}}, {{0x10, v}, {a, others}, {a + 8, player}});
    };
    // the melee graph's wrapper that eases each direction in and out instead of switching
    File M(melee); u32 MC = 0; for (u32 o : M.objects) if (M.name(o) == "MeleeWalkRunState_CBT") { MC = o; break; } need(MC != 0, "the direction blend");
    const string cbt = "BSCyclicBlendTransitionGenerator"; size_t p = M.d.find(cbt + '\0', M.classes); need(p != Bytes::npos, "the direction blend's class"); auto KC = e.new_class(get<u32>(M.d, p - 5), cbt);
    auto events = g.strings(0); int ids[4] = {(int)index_of(events, "CyclicFreeze"), (int)index_of(events, "CyclicCrossBlend"), -1, -1}; u32 MB = M.global.at(MC + 0x10); Bytes mb = M.blob(MB); Links ml = M.locals(MB); set_at(mb, in(ml, 0x10) + 0x1c, var("Direction"));
    auto ease = [&](const string& name, u32 ring, float time = .2f) {
        Bytes f = cut(M.d, M.at + MC, M.at + MC + 0x120); for (int i = 0; i < 4; ++i) set_at(f, 0x98 + 16 * i, ids[i]); need(std::fabs(get<float>(f, 0xdc) - .2) < 1e-6, "the direction blend's time"); set_at(f, 0xdc, time);
        u32 v = e.add(mb, BB, ml, {}); return e.add(f + name + '\0', KC, {{0x38, 0x120}}, {{0x10, v}, {0x90, ring}});
    };
    auto ring = [&](const string& name, const vector<u32>& kids) { return e.blender(BL, name, kids, 0, 0x31); };
    auto eight = [&](const string& tag, const string& speed) {
        vector<u32> c; for (auto& d : kDirections) { string n = "F76" + tag + d.name; u32 v = e.bind(CB, var(speed)), k = e.clip(CL, n, folder + n + ".hkt", -1, v); c.push_back(e.child(CH, k, (float)(d.degrees / 360.))); }
        return ease("F76" + tag + "_CBT", ring("F76" + tag + "_EightWay", c));
    };
    u32 SW = g.one("hkbClipGenerator", "SneakWalkForward");
    for (string s : {"Walk", "Jog", "Run"}) { u32 o = g.state(s) + 0x58, old = g.global.at(o); u32 n = eight(s, s + "SpeedMult"); e.repoint(o, old, selector("F76" + s + "_Selector", old, n)); }
    {   // leaning into a turn, above walk, jog and run as in 76, so their footsteps stay matched
        u32 o = 28736 + 0x58, old = g.global.at(o); need(g.name(old) == "MTLocomotionBlend_SM", "the movement state"); vector<u32> c; const pair<const char*, float> ways[] = {{"Right", -360.f}, {"None", 0.f}, {"Left", 360.f}};
        for (auto& w : ways) { u32 k = e.clip(CL, string("F76Move") + w.first, folder + "F76Lean" + w.first + ".hkt"); need(e.b[k + 0xbe] == 1, "a clip's mode"); e.b[k + 0xbe] = 0; c.push_back(e.child(CH, k, w.second)); }
        u32 v = e.bind(BB, var("TurnDeltaSmoothed")), l = e.blender(BL, "F76Move_LeanBlend", c, v, 0x10), add = e.child(CH, l, 1); set_at(e.b, add + 0x44, 0.f);
        u32 base = e.child(CH, old, 1), layer = e.blender(BL, "F76Move_LeanLayer", {base, add}, 0, 1); set_at<short>(e.b, layer + 0x98, 0);     // pass on the movement's own footstep timing, for sprints and turning animations
        e.repoint(o, old, selector("F76Lean_Selector", old, layer));
    }
    {   // sneaking: direction outside, speed inside, as in the melee graph
        const double q = 48.136 / 86.645; vector<u32> c; struct Pace { const char *tag, *more; double play, speed; }; const Pace paces[] = {{"SneakWalk", "Slow", q * .05, 5}, {"SneakWalk", "", q, 105.26}, {"SneakRun", "", 1, 222}};
        for (auto& d : kDirections) {
            vector<u32> k; for (auto& s : paces) { string n = string("F76") + s.tag + d.name; u32 x = e.clip(SW, n + s.more, folder + n + ".hkt", (float)s.play); k.push_back(e.child(CH, x, (float)s.speed)); }
            u32 v = e.bind(BB, var("Speed")), x = e.blender(BL, string("F76Sneak") + d.name + "_SpeedBlend", k, v, 0x11); c.push_back(e.child(CH, x, (float)(d.degrees / 360.)));
        }
        u32 o = g.state("MTSneakLocomotionBlend") + 0x58, old = g.global.at(o), n = ease("F76Sneak_CBT", ring("F76Sneak_EightWay", c)); e.repoint(o, old, selector("F76Sneak_Selector", old, n));
    }
    auto jump = [&](u32 at, const string& part) {                               // running jumps
        u32 old = g.global.at(at), first = old, t = g.global.count(old + 0x98) ? g.global.at(old + 0x98) : 0; if (part == "Land") { t = e.late(t); first = e.clip(old, "F76JumpRunLand", "Animations\\1HM\\JumpRunLand.hkt", -1, 0, t); }
        vector<u32> c = {e.child(CH, first, 0)}; const pair<const char*, float> ways[] = {{"Right", .25f}, {"Backward", .5f}, {"Left", .75f}};
        for (auto& w : ways) { string n = string("F76JumpRun") + w.first + part; u32 k = e.clip(old, n, folder + n + ".hkt", -1, 0, t); c.push_back(e.child(CH, k, w.second)); }
        u32 n = ease("F76JumpRun" + part + "_CBT", ring("F76JumpRun" + part + "_FourWay", c), .3f); e.repoint(at, old, selector("F76JumpRun" + part + "_Selector", old, n));
    };
    jump(g.state("MT JumpFromRun") + 0x58, ""); jump(g.state("MT_JumpRunFall") + 0x58, "Fall"); jump(g.one("hkbManualSelectorGenerator", "MT JumpLandToRun Selector") + 0xf0, "Land"); e.ease_in("jumpStart");
    return e.save();
}
// ---- the weapon and melee graphs already move eight ways; give the player's running landings 76's length ----
static Bytes landings(const Bytes& data, const Bytes& mt, const string& clip, const string& file, const string& ease)
{
    Editor e(data); const File& g = e.g; File m(mt); u32 player = index_of(g.strings(2), "iIsPlayer"), LC = g.one("hkbClipGenerator", clip); vector<u32> used; for (auto& x : g.global) if (x.second == LC) used.push_back(x.first);
    u32 t = e.late(g.global.at(LC + 0x98)), n = e.clip(LC, "F76JumpRunLand", "Animations\\" + file + ".hkt", -1, 0, t);
    u32 SL = m.one("hkbManualSelectorGenerator", "MTIdles Selector"), SB = m.global.at(SL + 0x10), like = 0; for (u32 o : g.objects) if (g.kind.at(o) == "hkbManualSelectorGenerator") { like = o; break; } need(like != 0, "a selector");
    u32 bind = g.global.at(like + 0x10); need(g.kind.at(bind) == "hkbVariableBindingSet" && m.u<int>(SB + 0x18) == 1, "a selector's variable"); Bytes b = m.blob(SB); Links l = m.locals(SB); set_at(b, in(l, 0x10) + 0x1c, player);
    u32 v = e.add(b, bind, l, {}); Bytes name = title("F76JumpRunLand_Selector"); u32 a = 0xd0 + (u32)name.size(), s = e.add(m.blob(SL).substr(0, 0xd0) + name + zeros(16), like, {{0x38, 0xd0}, {0x88, a}}, {{0x10, v}, {a, LC}, {a + 8, n}});
    for (u32 u : used) e.repoint(u, LC, s); if (!ease.empty()) e.ease_in(ease); return e.save();
}
map<string, Bytes> build_graphs(const Game& f4)
{
    try {
        Bytes mt = f4.get(kGraphs + "mtbehavior.hkx"), melee = f4.get(kGraphs + "meleebehavior.hkx"), weapon = f4.get(kGraphs + "weaponbehavior.hkx");
        return {{kGraphs + "mtbehavior.hkx", movement(mt, melee)}, {kGraphs + "meleebehavior.hkx", landings(melee, mt, "MTJumpLandToRun", "1HM\\JumpRunLand", "")}, {kGraphs + "weaponbehavior.hkx", landings(weapon, mt, "WPNJumpRunLand", "WPNJumpRunLand", "jumpStartTrans")}};
    } catch (const Problem&) { throw; } catch (const std::exception& x) {
        throw Problem(string("Fallout 4's behaviour files aren't the ones this was made for (") + x.what() + ").\nLet Steam verify Fallout 4's files, then try again.");
    }
}
