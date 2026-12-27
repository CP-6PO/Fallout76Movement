#include "lists.h"
static const double kPi = 3.14159265358979323846;
static string word(const Bytes& d, size_t& p) { u8 n = get<u8>(d, p); if (!n) { ++p; return ""; } string s = cut(d, p + 1, p + n); p += 1 + n; return s; }       // a length, the text, a zero
static Bytes put(const string& s) { return s.empty() ? Bytes(1, '\0') : (char)(s.size() + 1) + s + '\0'; }
static Bytes put_always(const string& s) { return Bytes(1, (char)(s.size() + 1)) + s + '\0'; }

// ---- speeds ----
struct Contour { string kind, event, variable; int state = 0; float value = 0; vector<Contour> parts; u8 directions = 0; float way[3] = {0, 0, 0}, speed = 0; string scale; Bytes raw_data; };
static Contour read_contour(const Bytes& d, size_t& p)
{
    Contour c; c.kind = word(d, p);
    if (starts(c.kind, "Coll")) { u32 n = get<u32>(d, p); p += 4; while (n--) c.parts.push_back(read_contour(d, p)); c.directions = get<u8>(d, p++); }
    else if (starts(c.kind, "Indi")) { for (float& x : c.way) { x = get<float>(d, p); p += 4; } c.scale = word(d, p); c.speed = get<float>(d, p); p += 4; }
    else if (starts(c.kind, "SpeedSam")) { size_t q = p; p += 20; u32 k = get<u32>(d, p); p += 4; while (k--) p += 8 + 8 * (size_t)get<u32>(d, p + 4); u32 m = get<u32>(d, p); p += 4 + 8 * (size_t)m + 1; c.raw_data = cut(d, q, p); }
    else throw std::runtime_error("a speed list of a new kind");
    c.event = word(d, p); c.variable = word(d, p); c.state = get<int>(d, p); c.value = get<float>(d, p + 4); p += 8; return c;
}
static Bytes write_contour(const Contour& c)
{
    Bytes o = put(c.kind); if (starts(c.kind, "Coll")) { o += raw((u32)c.parts.size()); for (auto& x : c.parts) o += write_contour(x); o += (char)c.directions; } else if (starts(c.kind, "Indi")) { for (float x : c.way) o += raw(x); o += put(c.scale) + raw(c.speed); } else o += c.raw_data;
    return o + put(c.event) + put(c.variable) + raw(c.state) + raw(c.value);
}
static Contour paces(const Paces& s, const string& scale, const string& event, int state)
{
    Contour c; c.kind = "CollectionAnimationSpeedContourName"; c.event = event; c.variable = "iSyncLocomotionSpeed"; c.state = state; c.directions = 1; const pair<const char*, int> ways[] = {{"000", 0}, {"045", 45}, {"090", 90}, {"140", 135}, {"180", 180}, {"225", 225}, {"270", 270}, {"310", 315}};
    for (auto& w : ways) { Contour x; x.kind = "IndividualClipAnimationSpeedContour"; double a = w.second * kPi / 180; x.way[0] = (float)std::sin(a); x.way[1] = (float)std::cos(a); x.scale = scale; x.speed = (float)s.at(w.first).speed; x.variable = c.variable; x.state = state; c.parts.push_back(x); }
    return c;
}
static Bytes all_round(const Bytes& b)                                          // a sneaking speed that only knew forward, for every direction
{
    need(get<u32>(b, 20) == 1, "a sneak speed list"); u32 m = get<u32>(b, 28); Bytes one = cut(b, 28, 32 + 8 * (size_t)m); size_t p = 32 + 8 * (size_t)m; u32 n = get<u32>(b, p); vector<float> sp; for (u32 i = 0; i < n; ++i) sp.push_back(get<float>(b, p + 8 + 8 * i));
    Bytes r = b.substr(0, 4) + raw((float)-kPi) + raw((float)kPi) + b.substr(12, 8) + raw<u32>(25); for (int j = 0; j < 25; ++j) r += raw((float)(-kPi + 2 * kPi * j / 24)) + one;
    const double ways[] = {0, kPi / 4, kPi / 2, 3 * kPi / 4, kPi, -kPi, -3 * kPi / 4, -kPi / 2, -kPi / 4}; r += raw((u32)(9 * sp.size())); for (double a : ways) for (float s : sp) r += raw((float)a) + raw(s); return r + b.back();
}
Bytes speed_list(const Bytes& old, const Paces& walk, const Paces& jog, const Paces& run)
{
    Bytes out = old.substr(0, 8); u32 n = get<u32>(old, 4); size_t p = 8;
    while (n--) {
        string name = word(old, p); Contour c = read_contour(old, p);
        if (starts(c.kind, "Coll")) { if (c.parts.size() == 3 && c.parts[0].event == "Walk" && c.parts[1].event == "Jog" && c.parts[2].event == "Run") c.parts = {paces(walk, "WalkSpeedMult", "Walk", 0), paces(jog, "JogSpeedMult", "Jog", 1), paces(run, "RunSpeedMult", "Run", 2)}; }
        else if (has(name, "Sneak") && c.raw_data.size() == 117) c.raw_data = all_round(c.raw_data);
        out += put(name) + write_contour(c);
    }
    return out;
}

// ---- travel and events ----
template <class F> static vector<int> keys(int n, int columns, F v, double tolerance)      // fewest samples that keep the path within tolerance
{
    vector<int> out; int i = 0;
    while (i < n - 1) {
        int j = n - 1;
        for (; j > i + 1; --j) { double worst = 0; for (int k = i; k <= j; ++k) for (int c = 0; c < columns; ++c) worst = std::max(worst, std::fabs(v(i, c) + (v(j, c) - v(i, c)) * ((double)(k - i) / (j - i)) - v(k, c))); if (worst <= tolerance) break; }
        out.push_back(j); i = j;
    }
    if (out.empty()) out.push_back(n - 1); return out;
}
Bytes travel_entry(const Taken& t)
{
    Bytes a, b; u32 na = 1, nb = 1; int n = (int)t.path.size(); float dur = (float)t.dur;
    if (!t.moves || n < 2) { a = raw(dur) + zeros(12); b = raw(dur) + zeros(12) + raw(1.f); }
    else {
        auto when = [&](int i) { return raw((float)(t.dur * i / (n - 1))); }; auto K = keys(n, 3, [&](int i, int c) { return (double)t.path[i][c]; }, 1); na = (u32)K.size(); for (int i : K) a += when(i) + raw(t.path[i][0]) + raw(t.path[i][1]) + raw(t.path[i][2]);
        vector<double> w(n); double turn = 0; w[0] = t.path[0][3]; for (int i = 1; i < n; ++i) { double d = (double)t.path[i][3] - t.path[i - 1][3]; if (std::fabs(d) >= kPi) { double m = std::fmod(d + kPi, 2 * kPi); if (m < 0) m += 2 * kPi; m -= kPi; if (m == -kPi && d > 0) m = kPi; turn += m - d; } w[i] = t.path[i][3] + turn; }
        K = keys(n, 1, [&](int i, int) { return w[i]; }, .02); nb = (u32)K.size(); for (int i : K) b += when(i) + zeros(8) + raw((float)std::sin(w[i] / 2)) + raw((float)std::cos(w[i] / 2));
    }
    Bytes o = raw(dur) + raw(na) + a + raw(nb) + b + raw((u32)t.marks.size()); for (auto& m : t.marks) o += raw((float)m.first) + put_always(m.second); return o;
}
struct Travel { string behavior; vector<pair<string, string>> clips; vector<pair<string, Range>> entries; size_t end; };
static Travel read_travel(const Bytes& d, size_t p)
{
    if (d.compare(p, 3, "V4\n")) throw std::runtime_error("a travel list of a new kind"); p += 3; Travel t; t.behavior = word(d, p); u32 n = get<u32>(d, p); p += 4; while (n--) { string a = word(d, p), b = word(d, p); t.clips.push_back({a, b}); }
    n = get<u32>(d, p); p += 4;
    while (n--) {
        string a = word(d, p); size_t s = p; p += 4; u32 k = get<u32>(d, p); p += 4 + 16 * (size_t)k; k = get<u32>(d, p); p += 4 + 20 * (size_t)k; k = get<u32>(d, p); p += 4; while (k--) { p += 4; word(d, p); }
        if (p > d.size()) throw std::out_of_range("a travel list without an end"); t.entries.push_back({a, {s, p}});
    }
    t.end = p; return t;
}
Bytes replace_travel(const Bytes& d, size_t at, const map<string, Bytes>& entries)
{
    Travel t; try { t = read_travel(d, at); } catch (const std::exception&) { return ""; } bool any = false; Bytes o = "V4\n" + put_always(t.behavior) + raw((u32)t.clips.size()); for (auto& c : t.clips) o += put_always(c.first) + put_always(c.second);
    o += raw((u32)t.entries.size()); for (auto& e : t.entries) { auto n = entries.find(swap_slashes(lower(e.first), '\\', '/')); any = any || n != entries.end(); o += put_always(e.first) + (n != entries.end() ? n->second : cut(d, e.second.first, e.second.second)); }
    return any ? o : Bytes();
}
// The single file packs a count, that many lists of clip events, another count, then the travel lists.
vector<pair<string, size_t>> packed_travel_lists(const Bytes& d)
{
    size_t p = 0; auto line = [&] { size_t e = d.find('\n', p); if (e == Bytes::npos) throw std::runtime_error("the travel lists"); string s = d.substr(p, e - p); p = e + 1; return s; };
    for (int n = std::stoi(line()); n; --n) {
        line(); if (d.compare(p, 3, "V4\n")) throw std::runtime_error("the clip events"); p += 3; word(d, p); u32 k = get<u32>(d, p); p += 4;
        while (k--) { word(d, p); word(d, p); p += 14; u32 m = get<u32>(d, p); p += 4; while (m--) { word(d, p); p += 5; } }
    }
    vector<pair<string, size_t>> r; for (int n = std::stoi(line()); n; --n) { string id = line(); r.push_back({id, p}); p = read_travel(d, p).end; } return r;
}
