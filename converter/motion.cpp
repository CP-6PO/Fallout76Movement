#include "motion.h"
static const double kPi = 3.14159265358979323846;

// ---- small geometry ----
static Vec operator+(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
static Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
static Vec operator*(const Vec& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
static double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
static double len(const Vec& a) { return std::sqrt(dot(a, a)); }
static Vec unit(const Vec& a) { return a * (1 / std::max(len(a), 1e-9)); }
static double clip(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }
static double fraction(double x) { x = std::fmod(x, 1); return x < 0 ? x + 1 : x; }
static Vec rotate(const Quat& q, const Vec& v) { Vec u = {q[0], q[1], q[2]}; return v + cross(u, cross(u, v) + v * q[3]) * 2; }
static Quat mul(const Quat& p, const Quat& q)
{
    Vec a = {p[0], p[1], p[2]}, b = {q[0], q[1], q[2]}, v = b * p[3] + a * q[3] + cross(a, b); return {v[0], v[1], v[2], p[3] * q[3] - dot(a, b)};
}
static Quat inverse(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
static double dot(const Quat& a, const Quat& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }
static Quat slerp(const Quat& a, const Quat& b, double t)
{
    double d = dot(a, b), sign = d < 0 ? -1 : 1, th = std::acos(clip(std::fabs(d), 0, 1)), s = std::sin(th), x = 1 - t, y = t;
    if (s > 1e-4) { x = std::sin((1 - t) * th) / s; y = std::sin(t * th) / s; }
    Quat r; for (int i = 0; i < 4; ++i) r[i] = x * a[i] + y * sign * b[i]; double n = std::sqrt(dot(r, r)); for (double& k : r) k /= n; return r;
}
static Quat turn(const Vec& axis, double angle) { double s = std::sin(angle / 2); return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle / 2)}; }
static vector<double> even(int n) { vector<double> u(n); for (int i = 0; i < n; ++i) u[i] = i * (1. / (n - 1)); u[n - 1] = 1; return u; }
static Pose sample(const Pose& p, const vector<double>& u)
{
    Pose r((int)u.size(), p.bones);
    for (int k = 0; k < r.n; ++k) {
        double x = u[k] * (p.n - 1); int i = std::min((int)x, p.n - 2); double f = x - i;
        for (int b = 0; b < p.bones; ++b) { r.T(k, b) = p.T(i, b) * (1 - f) + p.T(i + 1, b) * f; r.Q(k, b) = slerp(p.Q(i, b), p.Q(i + 1, b), f); }
    }
    return r;
}
static void close_loop(Pose& p) { for (int b = 0; b < p.bones; ++b) { p.T(p.n - 1, b) = p.T(0, b); p.Q(p.n - 1, b) = p.Q(0, b); } }
static bool is_helper(const string& n)                                          // weapon parts, the camera and hand targets: they stay as in Fallout 4
{
    for (const char* w : {"WeaponLeft", "WeaponBolt", "WeaponExtra", "WeaponMag", "WeaponOpt", "WeaponTrig", "WeaponIK", "Camera", "CamTarget", "AnimObj"}) if (starts(n, w)) return true;
    return false;
}

Body::Body(const string& root, const Game& g4, const Game& g7) : root(root), g4(g4), g7(g7), skel(g4.get(root.substr(0, root.size() - 11) + "characterassets/skeleton.hkx"))
{
    for (int i = 0; i < bones(); ++i) { const string& n = skel.names[i]; ix.insert({n, i}); if (is_helper(n)) helpers.push_back(i); if (starts(n, "AnimObj") || n == "WeaponLeft") props.push_back(i); }
    for (auto& n : bones76(g7.get(root.substr(0, root.size() - 11) + "characterassets/skeleton.hkx"))) { auto i = ix.find(n); map76.push_back(i == ix.end() ? -1 : i->second); }
    vector<bool> up(bones()); auto s = ix.find("Spine1"); if (s != ix.end()) up[s->second] = true;
    for (int i = 0; i < bones(); ++i) { int p = skel.parent[i]; if (p >= 0 && up[p]) up[i] = true; if (up[i]) upper.push_back(i); }
}
Pose Body::spread(const Anim& a) const
{
    Pose p(a.n, bones()); for (int f = 0; f < a.n; ++f) { for (int b = 0; b < p.bones; ++b) { p.T(f, b) = skel.t[b]; p.Q(f, b) = skel.q[b]; } for (int t = 0; t < a.tracks; ++t) { p.T(f, a.bone.at(t)) = a.pose.T(f, t); p.Q(f, a.bone[t]) = a.pose.Q(f, t); } }
    return p;
}
Cycle Body::cycle76(const string& path, const double* feet) const
{
    Cycle c; c.from = clip76(path); need(c.from.moves && c.from.path.size() >= 16, "a movement clip that doesn't move"); c.dur = c.from.dur;
    size_t last = c.from.path.size() - 16; for (int i = 0; i < 2; ++i) c.v[i] = (double)(float)(get<float>(c.from.path, last + 4 * i) / (float)c.dur);
    if (feet) { c.left = feet[0]; c.right = feet[1]; } else for (auto& t : c.from.marks) for (auto& m : t.second) if (m.second == "FootLeft") c.left = m.first / c.dur; else if (m.second == "FootRight") c.right = m.first / c.dur;
    if (c.left < 0 || c.right < 0) throw NoSteps(path);
    c.pose = spread(Anim(write_clip4(c.from))); return c;
}
Cycle Body::cycle4(const string& path) const
{
    Anim a(g4.get(path)); Cycle c; c.dur = a.dur; c.pose = spread(a); for (int i = 0; i < 2; ++i) c.v[i] = a.travel[i] / c.dur;
    for (auto& m : a.marks) if (m.second == "FootLeft" && c.left < 0) c.left = m.first / c.dur; else if (m.second == "FootRight" && c.right < 0) c.right = m.first / c.dur;
    return c;
}

void Body::world(const Pose& p, vector<Vec>& w, vector<Quat>& r) const
{
    w.resize(p.t.size()); r.resize(p.q.size());
    for (int f = 0; f < p.n; ++f) for (int b = 0; b < p.bones; ++b) {
        size_t i = (size_t)f * p.bones + b; int a = skel.parent[b]; if (a < 0) { w[i] = p.t[i]; r[i] = p.q[i]; continue; }
        size_t j = (size_t)f * p.bones + a; w[i] = w[j] + rotate(r[j], p.t[i]); r[i] = mul(r[j], p.q[i]);
    }
}
// Blending two wide strides by angle drops the feet; keep them on the path between the two and bend the knees to reach.
void Body::plant(Pose& p, const Pose& a, const Pose& b, double t) const
{
    vector<Vec> wa, wb, w; vector<Quat> ra, rb, r; world(a, wa, ra); world(b, wb, rb);
    for (const char* side : {"LLeg_", "RLeg_"}) {
        int h = ix.at(string(side) + "Thigh"), k = ix.at(string(side) + "Calf"), o = ix.at(string(side) + "Foot"), up = skel.parent[h]; world(p, w, r);
        for (int f = 0; f < p.n; ++f) {
            size_t i = (size_t)f * p.bones; Vec H = w[i + h], K = w[i + k], F = w[i + o], goal = wa[i + o] * (1 - t) + wb[i + o] * t; Quat foot = slerp(ra[i + o], rb[i + o], t);
            double l1 = len(K - H), l2 = len(F - K), d = std::min(len(goal - H), (l1 + l2) * .9995), bent = std::acos(clip(dot(unit(K - H), unit(F - K)), -1, 1));
            double want = kPi - std::acos(clip((l1 * l1 + l2 * l2 - d * d) / (2 * l1 * l2), -1, 1));
            Quat r1 = turn(unit(cross(K - H, F - K)), want - bent); Vec u = unit(K + rotate(r1, F - K) - H), v = unit(goal - H), ax = cross(u, v); Quat r2 = turn(unit(ax), std::atan2(len(ax), dot(u, v)));
            Quat thigh = mul(r2, r[i + h]), calf = mul(r2, mul(r1, r[i + k]));
            p.Q(f, h) = mul(inverse(r[i + up]), thigh); p.Q(f, k) = mul(inverse(thigh), calf); p.Q(f, o) = mul(inverse(calf), foot);
        }
    }
}
// 76's hips and legs under Fallout 4's own chest, arms and gun, with the twist spread over the spine.
void Body::under(Pose& p, const Pose& x) const
{
    vector<Vec> w; vector<Quat> a, b; world(p, w, a); world(x, w, b); int s1 = ix.at("Spine1"), s2 = ix.at("Spine2"), ch = ix.at("Chest");
    for (int f = 0; f < p.n; ++f) {
        size_t i = (size_t)f * p.bones; for (int u : upper) { p.T(f, u) = x.T(f, u); p.Q(f, u) = x.Q(f, u); }
        map<int, Quat> done; const pair<int, double> spine[] = {{s1, 1. / 3}, {s2, 2. / 3}, {ch, 1.}};
        for (auto& s : spine) { Quat q = slerp(a[i + s.first], b[i + s.first], s.second); int up = skel.parent[s.first]; auto d = done.find(up); p.Q(f, s.first) = mul(inverse(d == done.end() ? a[i + up] : d->second), q); done[s.first] = q; }
    }
}

Cycle shift(const Cycle& c, double left)
{
    double d = fraction(c.left - left); auto u = even(c.pose.n); for (double& x : u) x = fraction(x + d); u.back() = u[0];
    Cycle r = c; r.pose = sample(c.pose, u); r.left = fraction(left); r.right = fraction(c.right - d); return r;
}
Cycle Body::mix(const Cycle& x, const Cycle& y, double degrees) const
{
    double want = degrees * kPi / 180, t = 0, best = 1e9;
    for (int i = 0; i <= 200; ++i) { double k = i == 200 ? 1 : i * (1. / 200), a = std::atan2(x.v[0] * (1 - k) + y.v[0] * k, x.v[1] * (1 - k) + y.v[1] * k) - want, e = std::fabs(std::atan2(std::sin(a), std::cos(a))); if (e < best) { best = e; t = k; } }
    int n = std::max(x.pose.n, y.pose.n); auto u = even(n); Pose a = sample(x.pose, u), b = sample(y.pose, u); Cycle r = x; r.pose = Pose(n, a.bones);
    for (size_t i = 0; i < a.t.size(); ++i) { r.pose.t[i] = a.t[i] * (1 - t) + b.t[i] * t; r.pose.q[i] = slerp(a.q[i], b.q[i], t); }
    plant(r.pose, a, b, t); for (int i = 0; i < 2; ++i) r.v[i] = x.v[i] * (1 - t) + y.v[i] * t;
    double m = x.speed() * (1 - t) + y.speed() * t, s = r.speed(); for (double& v : r.v) v = v / s * m; r.dur = x.dur * (1 - t) + y.dur * t; return r;
}
Ring Body::ring(const Ring& own, double plant) const
{
    Ring r; for (auto& c : own) r[c.first] = shift(c.second, plant);
    r["090"] = mix(r.at("045"), r.at("140"), 90); r["270"] = mix(r.at("225"), r.at("320"), 270); return r;
}

// ---- storing ----
Bytes store(const Clip& from, const Pose& p, const vector<Mark>& marks)
{
    int n = p.n; vector<vector<float>> dt; vector<vector<Quat>> dr; Bytes st, sr, to, ro;
    for (int b = 0; b < p.bones; ++b) {
        for (int c = 0; c < 3; ++c) {
            double lo = 1e30, hi = -1e30; for (int f = 0; f < n; ++f) { lo = std::min(lo, p.T(f, b)[c]); hi = std::max(hi, p.T(f, b)[c]); }
            u16 k = 0; if (hi - lo < 1e-4) { if (std::fabs(p.T(0, b)[c]) > 1e-6) { k = (u16)(st.size() / 4 << 2 | 1); st += raw((float)p.T(0, b)[c]); } }
            else { k = (u16)(dt.size() << 2 | 2); vector<float> v(n); for (int f = 0; f < n; ++f) v[f] = (float)p.T(f, b)[c]; dt.push_back(v); }
            to += raw(k);
        }
        to += raw<u16>(0); vector<Quat> q(n); bool still = true;
        for (int f = 0; f < n; ++f) { q[f] = p.Q(f, b); if (f && dot(q[f], q[f - 1]) < 0) for (double& x : q[f]) x = -x; for (int c = 0; c < 4; ++c) if (std::fabs(q[f][c] - q[0][c]) >= 1e-5) still = false; }
        if (still) { ro += raw((u16)(sr.size() / 16 << 2 | 1)); for (double x : q[0]) sr += raw((float)x); } else { ro += raw((u16)(dr.size() << 2 | 2)); dr.push_back(q); }
    }
    Bytes d1, d2; for (int f = 0; f < n; ++f) { for (auto& v : dt) d1 += raw(v[f]); for (auto& v : dr) for (double x : v[f]) d2 += raw((float)x); }
    Clip c; c.frames = true; c.dur = from.dur; c.tracks = p.bones; c.count = n; c.bone = from.bone; c.hint = from.hint; c.skeleton = from.skeleton; c.moves = from.moves; c.up = from.up; c.path_time = from.path_time; c.path = from.path;
    c.arrays = {{d1, 4}, {st, 4}, {to, 8}, {d2, 16}, {sr, 16}, {ro, 2}, {"", 4}, {"", 4}, {zeros(8 * (size_t)p.bones), 8}, {"", 4}};
    c.marks.resize(p.bones); for (auto& m : marks) c.marks[0].second.push_back({(float)m.first, m.second});
    Bytes w = write_clip4(c); Anim back(w); need(back.n == n && back.tracks == p.bones, "a clip did not survive being written");
    for (size_t i = 0; i < p.t.size(); ++i) { need(len(back.pose.t[i] - p.t[i]) < 4e-4, "a clip did not survive being written"); need(std::fabs(dot(back.pose.q[i], p.q[i])) > 1 - 1e-5, "a clip did not survive being written"); }
    return w;
}
static Pose retime(const Cycle& c, double dur) { Pose p = sample(c.pose, even(std::max(8, (int)std::nearbyint(dur * 30) + 1))); close_loop(p); return p; }
static Bytes finish(const Cycle& c, const Pose& p, double dur, const double* v)
{
    vector<Mark> m; for (auto& s : {pair<double, string>{c.left, "Left"}, {c.right, "Right"}}) for (const char* k : {"Foot", "Sync"}) m.push_back({std::max(1e-5, s.first * dur), k + s.second});
    std::sort(m.begin(), m.end()); Clip f = c.from; f.dur = (float)dur; f.bone.clear(); f.path_time = (float)dur; f.path.clear();
    for (double x : even(p.n)) f.path += raw((float)(x * v[0] * dur)) + raw((float)(x * v[1] * dur)) + zeros(8);
    return store(f, p, m);
}
Bytes Body::fit(const Cycle& c, const Cycle& x, const double* v, bool legs_only) const
{
    double dur = c.dur * c.speed() / std::hypot(v[0], v[1]); Pose p = retime(c, dur);
    auto u = even(p.n); double land = x.left < 0 ? kPlant : x.left; for (double& k : u) k = fraction(k + land - kPlant); Pose f = sample(x.pose, u); close_loop(f);
    if (legs_only) under(p, f);
    for (int k = 0; k < p.n; ++k) { for (int b : props) { f.T(k, b) = x.pose.T(0, b); f.Q(k, b) = x.pose.Q(0, b); } for (int b : helpers) { p.T(k, b) = f.T(k, b); p.Q(k, b) = f.Q(k, b); } }
    return finish(c, p, dur, v);
}
Bytes Body::loose(const Cycle& c, double speed, double* v) const
{
    double s = speed ? c.speed() / speed : 1, dur = c.dur * s; Pose p = retime(c, dur); Anim y(g4.get(root + "mt/neutral/runforward.hkx"));
    for (int b : helpers) { int t = y.track(b); if (t >= 0) for (int f = 0; f < p.n; ++f) { p.T(f, b) = y.pose.T(0, t); p.Q(f, b) = y.pose.Q(0, t); } }
    v[0] = c.v[0] / s; v[1] = c.v[1] / s; return finish(c, p, dur, v);
}

// ---- clips taken over whole ----
static Bytes small_rotation(Quat q)
{
    double n = std::sqrt(dot(q, q)); for (double& x : q) x /= n; int big = 0; for (int i = 1; i < 4; ++i) if (std::fabs(q[i]) > std::fabs(q[big])) big = i;
    u64 v = (u64)big << 36 | (u64)(q[big] < 0) << 38; for (int i = 0, k = 0; i < 4; ++i) if (i != big) v |= (u64)clip(std::nearbyint(q[i] / 0.000345436) + 2047, 0, 4095) << 12 * k++;
    return raw(v).substr(0, 5);
}
static bool is_step(const string& s) { return s == "FootLeft" || s == "FootRight" || s == "SyncLeft" || s == "SyncRight" || s == "FootSprintLeft" || s == "FootSprintRight"; }
Taken Body::take(const string& source, const Bytes& base, bool find_feet, bool landing) const
{
    Anim y(base); Clip o = clip76(source); vector<Vec> w; vector<Quat> r; int frames = 0; if (find_feet) { Pose p = spread(Anim(write_clip4(o))); frames = p.n; world(p, w, r); }
    // hold weapon parts, the camera and hand targets where Fallout 4's own clip holds them
    vector<int> own; for (u16 b : bone_list(o)) own.push_back(b); if (own.empty()) for (u32 i = 0; i < o.tracks; ++i) own.push_back((int)i);
    map<u32, int> hold; for (size_t t = 0; t < own.size(); ++t) if (is_helper(skel.names.at(own[t]))) { int k = y.track(own[t]); if (k >= 0) hold[(u32)t] = k; }
    if (!hold.empty() && !o.frames) {
        Bytes out, at;
        for (u32 i = 0; i < o.blocks; ++i) {
            size_t s = get<u32>(o.block_at, 4 * i), e, end = i + 1 < o.blocks ? get<u32>(o.block_at, 4 * i + 4) : o.data.size(); auto R = track_ranges(o.data, s, o.mask, o.tracks, e); Bytes head = cut(o.data, s, s + o.mask), body;
            for (u32 t = 0; t < R.size(); ++t) {
                auto h = hold.find(t); if (h == hold.end()) { body += cut(o.data, R[t].first, R[t].second); continue; }
                head.replace(4 * t, 4, Bytes("\x45\x07\x0f\x00", 4)); for (double x : y.pose.T(0, h->second)) body += raw((float)x); body += small_rotation(y.pose.Q(0, h->second)) + zeros(3);
            }
            at += raw((u32)out.size()); out += pad_to(head + body + (o.floats ? cut(o.data, e, end) : Bytes()), 16);
        }
        o.data = out; o.block_at = at;
    }
    // the events Fallout 4 expects, at the times 76 has them
    double dur = o.dur, stretch = dur / std::max((double)y.dur, 1e-6); vector<Mark> m7, m; map<string, vector<double>> when; for (auto& t : o.marks) for (auto& x : t.second) { m7.push_back({x.first, x.second}); when[lower(x.second)].push_back(x.first); }
    bool steps7 = false, down = false; set<string> steps4; for (auto& x : m7) steps7 = steps7 || is_step(x.second); for (auto& x : y.marks) { if (is_step(x.second)) steps4.insert(x.second); down = down || x.second == "JumpDown"; }
    map<string, size_t> seen; for (auto& x : y.marks) { if (is_step(x.second) && steps7) continue; auto& l = when[lower(x.second)]; size_t k = seen[lower(x.second)]++; m.push_back({k < l.size() ? l[k] : std::min(x.first * stretch, dur), x.second}); }
    for (auto& x : m7) if (is_step(x.second) && (steps4.count(x.second) || has(x.second, "Foot") || steps4.empty())) m.push_back(x);
    if (!down) for (auto& x : m7) if (x.second == "JumpDown") m.push_back(x);
    if (!steps4.empty() && !steps7 && find_feet) {                              // sprints in 76 carry no footsteps: find where each foot lands
        m.erase(std::remove_if(m.begin(), m.end(), [](const Mark& x) { return is_step(x.second); }), m.end());
        for (const char* side : {"Left", "Right"}) {
            int b = ix.at(string(1, side[0]) + "Leg_Foot"), n = frames - 1; auto z = [&](int f) { return w[(size_t)f * bones() + b][2]; }; double lo = 1e30, hi = -1e30; for (int f = 0; f < n; ++f) { lo = std::min(lo, z(f)); hi = std::max(hi, z(f)); }
            double line = lo + .15 * (hi - lo); for (int f = 0; f < n; ++f) if (z(f) < line && !(z(f ? f - 1 : n - 1) < line)) for (const char* k : {"Foot", "FootSprint", "Sync"}) if (steps4.count(string(k) + side)) m.push_back({f * dur / n, string(k) + side});
        }
    }
    for (auto& x : m) x.first = std::max(x.first, 1e-5); std::sort(m.begin(), m.end());
    if (landing) { bool any = false; for (auto& x : m) if (x.second == "jumpEndToRun") { x.first = dur - .1; any = true; } if (any) { auto e = std::unique(m.begin(), m.end(), [](const Mark& a, const Mark& b) { return a == b; }); m.erase(e, m.end()); std::sort(m.begin(), m.end()); } }     // 76 leaves a landing a tenth of a second before its end
    if (o.marks.size() < std::max(1u, o.tracks) && o.marks.size() < 2) o.marks.resize(std::max(1u, o.tracks)); for (auto& t : o.marks) t.second.clear(); for (auto& x : m) o.marks[0].second.push_back({(float)x.first, x.second});
    Taken t; t.file = write_clip4(o); t.dur = dur; t.marks = Anim(t.file).marks; t.moves = o.moves;
    for (size_t p = 0; p + 16 <= o.path.size(); p += 16) t.path.push_back({get<float>(o.path, p), get<float>(o.path, p + 4), get<float>(o.path, p + 8), get<float>(o.path, p + 12)});
    return t;
}
