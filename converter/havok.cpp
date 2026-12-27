#include "havok.h"
static size_t align(size_t x, size_t n) { return (x + n - 1) / n * n; }

// ---- Fallout 76's tagged files ----
static u64 big(const Bytes& b, size_t p, int n) { u64 v = 0; for (int i = 0; i < n; ++i) v = v << 8 | get<u8>(b, p + i); return v; }
static u64 varint(const Bytes& b, size_t& p)
{
    u8 c = get<u8>(b, p); u64 v; int n;
    if (c < 0x80) { v = c; n = 1; } else if (c < 0xc0) { v = big(b, p, 2) & 0x3fff; n = 2; } else if (c < 0xe0) { v = big(b, p, 3) & 0x1fffff; n = 3; }
    else if (c < 0xe8) { v = big(b, p, 4) & 0x7ffffff; n = 4; } else if (c < 0xf0) { v = (u64)(c & 7) << 32 | big(b, p + 1, 4); n = 5; } else { v = (u64)(c & 7) << 40 | big(b, p + 1, 5); n = 6; }
    p += n; return v;
}
struct Tagged {
    struct Type { u32 parent = 0; size_t size = 0; vector<std::tuple<string, u32, u32>> fields; };
    struct Item { u32 type, at, count; };
    const Bytes& b; size_t data; vector<string> names; map<u32, Type> types; vector<Item> items;
    typedef map<string, Range> Sections;
    static Sections sections(const Bytes& b, Range r)
    {
        Sections o; size_t p = r.first;
        while (p + 8 <= r.second) { size_t n = big(b, p, 4) & 0x3fffffff; if (n < 8) break; o[b.substr(p + 4, 4)] = {p + 8, p + n}; p += n; }
        return o;
    }
    static const Range& pick(const Sections& s, const char* one, const char* two) { auto i = s.find(one); return i != s.end() ? i->second : s.at(two); }
    explicit Tagged(const Bytes& b) : b(b)
    {
        auto top = sections(b, sections(b, {0, b.size()}).at("TAG0")); data = top.at("DATA").first; auto ty = sections(b, top.at("TYPE"));
        auto words = [&](Range r) { vector<string> w; size_t p = r.first; while (p < r.second) { size_t e = std::min(b.find('\0', p), r.second); w.push_back(b.substr(p, e - p)); p = e + 1; } w.push_back(""); return w; };
        auto T = words(pick(ty, "TSTR", "TST1")), F = words(pick(ty, "FSTR", "FST1"));
        size_t p = pick(ty, "TNAM", "TNA1").first; u64 n = varint(b, p); names.push_back("");
        for (u64 i = 1; i < n; ++i) { names.push_back(T.at(varint(b, p))); for (u64 k = varint(b, p); k; --k) { varint(b, p); varint(b, p); } }
        Range r = pick(ty, "TBOD", "TBDY"); p = r.first;
        while (p < r.second) {
            u32 i = (u32)varint(b, p); if (!i) break; Type t; t.parent = (u32)varint(b, p); u64 has = varint(b, p);
            if (has & 1) varint(b, p); if (has & 2) varint(b, p); if (has & 4) varint(b, p);
            if (has & 8) { t.size = varint(b, p); varint(b, p); } if (has & 16) varint(b, p);
            if (has & 32) for (u64 k = varint(b, p) & 0xffff; k; --k) { string f = F.at(varint(b, p)); varint(b, p); u32 o = (u32)varint(b, p), y = (u32)varint(b, p); t.fields.push_back({f, o, y}); }
            if (has & 64) for (u64 k = varint(b, p); k; --k) { varint(b, p); varint(b, p); }
            if (has & 128) varint(b, p);
            types[i] = t;
        }
        r = sections(b, top.at("INDX")).at("ITEM");
        for (p = r.first; p + 12 <= r.second; p += 12) items.push_back({get<u32>(b, p) & 0xffffff, get<u32>(b, p + 4), get<u32>(b, p + 8)});
    }
    u32 offset(u32 type, const string& field) const
    {
        while (type) { auto& t = types.at(type); for (auto& f : t.fields) if (std::get<0>(f) == field) return std::get<1>(f); type = t.parent; }
        throw std::out_of_range("no field called " + field);
    }
    int find(const string& name) const { for (size_t i = 0; i < items.size(); ++i) if (names.at(items[i].type) == name) return (int)i; return -1; }
    size_t field(int item, const string& name) const { return data + items.at(item).at + offset(items[item].type, name); }
    u32 link(int item, const string& name) const { return get<u32>(b, field(item, name)); }
    Bytes array(int item, const string& name, size_t size) const { u32 i = link(item, name); if (!i) return ""; auto& q = items.at(i); return cut(b, data + q.at, data + q.at + size * q.count); }
    string text(u32 i) const { if (!i) return ""; auto& q = items.at(i); return cut(b, data + q.at, data + q.at + q.count).c_str(); }
};
vector<string> bones76(const Bytes& d)
{
    Tagged t(d); auto& q = t.items.at(t.link(t.find("hkaSkeleton"), "bones")); vector<string> r;
    for (u32 k = 0; k < q.count; ++k) r.push_back(t.text(get<u32>(d, t.data + q.at + k * t.types.at(q.type).size + t.offset(q.type, "name"))));
    return r;
}

static const pair<const char*, int> kArrays[10] = {{"dynamicTranslations", 4}, {"staticTranslations", 4}, {"translationTypeAndOffsets", 8}, {"dynamicRotations", 16}, {"staticRotations", 16},
    {"rotationTypeAndOffsets", 2}, {"dynamicScales", 4}, {"staticScales", 4}, {"scaleTypeAndOffsets", 8}, {"floats", 4}};

Clip read_clip76(const Bytes& d)
{
    Tagged t(d); Clip c; int A = t.find("hkaLosslessCompressedAnimation"), B = t.find("hkaAnimationBinding"); c.frames = A >= 0; if (A < 0) A = t.find("hkaSplineCompressedAnimation");
    need(A >= 0 && B >= 0, "a Fallout 76 clip of a new kind");
    auto u = [&](const char* n) { return get<u32>(d, t.field(A, n)); }; auto f = [&](const char* n) { return get<float>(d, t.field(A, n)); };
    c.dur = f("duration"); c.tracks = u("numberOfTransformTracks"); c.floats = u("numberOfFloatTracks"); c.count = u("numFrames");
    if (c.frames) for (auto& k : kArrays) c.arrays.push_back({t.array(A, k.first, k.second), k.second});
    else {
        c.blocks = u("numBlocks"); c.per_block = u("maxFramesPerBlock"); c.mask = u("maskAndQuantizationSize"); c.block_time = f("blockDuration"); c.block_inverse = f("blockInverseDuration"); c.frame_time = f("frameDuration");
        c.block_at = t.array(A, "blockOffsets", 4); c.float_at = t.array(A, "floatBlockOffsets", 4); c.trans_at = t.array(A, "transformOffsets", 4); c.floats_at = t.array(A, "floatOffsets", 4); c.data = t.array(A, "data", 1);
    }
    if (u32 i = t.link(A, "annotationTracks")) {
        auto& q = t.items.at(i);
        for (u32 k = 0; k < q.count; ++k) {
            size_t p = t.data + q.at + 24 * k; vector<pair<float, string>> L;
            if (u32 e = get<u32>(d, p + 8)) { auto& r = t.items.at(e); for (u32 j = 0; j < r.count; ++j) { size_t x = t.data + r.at + 16 * j; L.push_back({get<float>(d, x), t.text(get<u32>(d, x + 8))}); } }
            c.marks.push_back({t.text(get<u32>(d, p)), L});
        }
    }
    c.bone = t.array(B, "transformTrackToBoneIndices", 2); c.slots = t.array(B, "floatTrackToFloatSlotIndices", 2); c.hint = get<u8>(d, t.field(B, "blendHint"));
    string s = t.text(t.link(B, "originalSkeletonName")); if (!s.empty()) c.skeleton = s;
    if (u32 m = t.link(A, "extractedMotion")) {
        need(t.names.at(t.items.at(m).type) == "hkaDefaultAnimatedReferenceFrame", "travel of a new kind");
        c.moves = true; size_t p = t.field(m, "up"); c.up = cut(d, p, p + 32); c.path_time = get<float>(d, t.field(m, "duration")); c.path = t.array(m, "referenceFrameSamples", 16);
    }
    return c;
}

// ---- writing Fallout 4's files ----
struct Writer {
    Bytes b; vector<pair<u32, u32>> local, global; vector<pair<u32, string>> kinds;
    u32 room(size_t n = 16) { b = pad_to(std::move(b), n); return (u32)b.size(); }
    u32 add(const Bytes& x, size_t n = 16) { u32 o = room(n); b += x; return o; }
    void head(u32 at, u32 count) { set_at<u64>(b, at, 0); set_at<u32>(b, at + 8, count); set_at<u32>(b, at + 12, count | 0x80000000); }
    void array(u32 at, const Bytes& x, u32 count) { head(at, count); if (count) { u32 o = add(x); local.push_back({at, o}); } }
    void text(u32 at, const string& x) { u32 o = add(x + '\0', 2); local.push_back({at, o}); }
};
Bytes write_clip4(const Clip& c)
{
    vector<pair<u32, string>> classes = {{0x33d42383, "hkClass"}, {0xb0efa719, "hkClassMember"}, {0x8a3609cf, "hkClassEnum"}, {0xce6f8a6c, "hkClassEnumItem"}, {0x2772c11e, "hkRootLevelContainer"}, {0x26859f4c, "hkaAnimationContainer"}};
    const string kind = c.frames ? "hkaLosslessCompressedAnimation" : "hkaSplineCompressedAnimation"; classes.push_back({c.frames ? 0x278bffe8 : 0x8c3b5f7e, kind});
    if (c.moves) classes.push_back({0x60f8e0b8, "hkaDefaultAnimatedReferenceFrame"});
    classes.push_back({0x0faf9150, "hkaAnimationBinding"}); classes.push_back({0x1de13a73, "hkMemoryResourceContainer"});
    Bytes names; map<string, u32> where; for (auto& k : classes) { names += raw(k.first) + '\x09'; where[k.second] = (u32)names.size(); names += k.second + '\0'; } names = pad_to(names, 16, '\xff');
    Writer w; u32 r = w.add(zeros(16)); w.kinds.push_back({r, "hkRootLevelContainer"}); u32 v = w.add(zeros(48)); w.head(r, 2); w.local.push_back({r, v});
    w.text(v, "Merged Animation Container"); w.text(v + 8, "hkaAnimationContainer"); w.text(v + 24, "Resource Data"); w.text(v + 32, "hkMemoryResourceContainer");
    u32 h = w.add(zeros(96)); w.kinds.push_back({h, "hkaAnimationContainer"}); w.global.push_back({v + 16, h}); for (u32 k = 16; k < 96; k += 16) w.head(h + k, 0);
    u32 pa = w.add(zeros(8)), pb = w.add(zeros(8)); w.head(h + 32, 1); w.local.push_back({h + 32, pa}); w.head(h + 48, 1); w.local.push_back({h + 48, pb});
    u32 A = w.add(zeros(c.frames ? 224 : 176)); w.kinds.push_back({A, kind}); w.global.push_back({pa, A});
    set_at<u32>(w.b, A + 16, c.frames ? 0 : 3); set_at(w.b, A + 20, c.dur); set_at(w.b, A + 24, c.tracks); set_at(w.b, A + 28, c.floats);
    if (c.frames) set_at(w.b, A + 216, c.count);
    else { u32 k = A + 56; for (u32 x : {c.count, c.blocks, c.per_block, c.mask}) { set_at(w.b, k, x); k += 4; } for (float x : {c.block_time, c.block_inverse, c.frame_time}) { set_at(w.b, k, x); k += 4; } }
    u32 n = (u32)c.marks.size(), t = w.add(zeros(24 * n)); w.head(A + 40, n); if (n) w.local.push_back({A + 40, t});
    for (u32 k = 0; k < n; ++k) {
        w.text(t + 24 * k, c.marks[k].first); auto& L = c.marks[k].second; w.head(t + 24 * k + 8, (u32)L.size()); if (L.empty()) continue;
        Bytes q; for (auto& m : L) q += raw(m.first) + zeros(12); u32 o = w.add(q); w.local.push_back({t + 24 * k + 8, o}); for (size_t j = 0; j < L.size(); ++j) w.text(o + 16 * (u32)j + 8, L[j].second);
    }
    for (size_t k = 0; k < c.arrays.size(); ++k) w.array(A + 56 + 16 * (u32)k, c.arrays[k].first, (u32)(c.arrays[k].first.size() / c.arrays[k].second));
    if (c.moves) { u32 m = w.add(zeros(96)); w.kinds.push_back({m, "hkaDefaultAnimatedReferenceFrame"}); w.global.push_back({A + 32, m}); w.b.replace(m + 32, 32, c.up); set_at(w.b, m + 64, c.path_time); w.array(m + 72, c.path, (u32)c.path.size() / 16); }
    if (!c.frames) { u32 k = A + 88; for (const Bytes* x : {&c.block_at, &c.float_at, &c.trans_at, &c.floats_at}) { w.array(k, *x, (u32)x->size() / 4); k += 16; } w.array(A + 152, c.data, (u32)c.data.size()); }
    u32 B = w.add(zeros(96)); w.kinds.push_back({B, "hkaAnimationBinding"}); w.global.push_back({pb, B}); w.global.push_back({B + 24, A}); w.head(B + 64, 0); w.b[B + 80] = (char)c.hint;
    w.text(B + 16, c.skeleton); w.array(B + 32, c.bone, (u32)c.bone.size() / 2); w.array(B + 48, c.slots, (u32)c.slots.size() / 2);
    u32 R = w.add(zeros(80)); w.kinds.push_back({R, "hkMemoryResourceContainer"}); w.global.push_back({v + 40, R}); w.head(R + 32, 0); w.head(R + 48, 0); w.room();
    std::sort(w.local.begin(), w.local.end()); std::sort(w.global.begin(), w.global.end());
    Bytes l, g, k; for (auto& x : w.local) l += raw(x.first) + raw(x.second); for (auto& x : w.global) g += raw(x.first) + raw<u32>(2) + raw(x.second); for (auto& x : w.kinds) k += raw(x.first) + raw<u32>(0) + raw(where.at(x.second));
    l = pad_to(l, 16, '\xff'); g = pad_to(g, 16, '\xff'); k = pad_to(k, 16, '\xff');
    static const u8 start[80] = {0x57, 0xe0, 0xe0, 0x57, 0x10, 0xc0, 0xc0, 0x10, 0, 0, 0, 0, 0x0b, 0, 0, 0, 8, 1, 0, 1, 3, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x4b, 0, 0, 0,
        'h', 'k', '_', '2', '0', '1', '4', '.', '1', '.', '0', '-', 'r', '1', 0, 0xff, 0, 0, 0, 0, 0x15, 0, 0x10, 0, 0x14, 0, 0, 0};
    u32 z = 0x110, C = (u32)names.size(), D = z + C, N = (u32)w.b.size(), e1 = N + (u32)l.size(), e2 = e1 + (u32)g.size(), e3 = e2 + (u32)k.size(); Bytes out((const char*)start, 80);
    auto section = [&](string s, std::initializer_list<u32> q) { s.resize(19, '\0'); out += s + '\xff'; for (u32 x : q) out += raw(x); out += Bytes(16, '\xff'); };
    section("__classnames__", {z, C, C, C, C, C, C}); section("__types__", {D, 0, 0, 0, 0, 0, 0}); section("__data__", {D, N, e1, e2, e3, e3, e3});
    return out + names + w.b + l + g + k;
}

// ---- moving a clip onto Fallout 4's skeleton without touching its compressed data ----
vector<Range> track_ranges(const Bytes& d, size_t block, u32 mask, u32 tracks, size_t& o)
{
    vector<Range> r; o = block + mask;
    for (u32 t = 0; t < tracks; ++t) {
        size_t s = o; u8 q = get<u8>(d, block + 4 * t); int kinds[3] = {q & 3, q >> 2 & 15, q >> 6 & 3};
        for (int w = 0; w < 3; ++w) {
            u8 f = get<u8>(d, block + 4 * t + 1 + w);
            if (w == 1) {
                static const map<int, Range> sizes = {{0, {4, 4}}, {1, {5, 1}}, {2, {6, 2}}, {5, {16, 4}}}; Range z = sizes.at(kinds[1]);
                if (f & 0xf0) { u32 n = get<u16>(d, o), g = get<u8>(d, o + 2); o = align(o + 3 + n + g + 2, z.second) + z.first * (n + 1); } else if (f & 15) o = align(o, z.second) + z.first;
                o = align(o, 4); continue;
            }
            if (f & 0xf0) {
                u32 n = get<u16>(d, o), g = get<u8>(d, o + 2), m = 0; o = align(o + 3 + n + g + 2, 4);
                for (int c = 0; c < 3; ++c) if (f & 16 << c) { ++m; o += 8; } else if (f & 1 << c) o += 4;
                o += (n + 1) * m * (kinds[w] ? 2 : 1);
            } else for (int c = 0; c < 3; ++c) if (f & 1 << c) o += 4;
            o = align(o, 4);
        }
        r.push_back({s, o});
    }
    return r;
}
Clip convert(const Bytes& d, const vector<int>& M, int bones)
{
    Clip c = read_clip76(d); vector<int> bl; for (u16 x : bone_list(c)) bl.push_back((short)x); if (bl.empty()) for (u32 i = 0; i < c.tracks; ++i) bl.push_back((int)i);
    vector<u32> keep; vector<bool> kept(bl.size()); for (size_t t = 0; t < bl.size(); ++t) if (M.at(bl[t]) >= 0) { keep.push_back((u32)t); kept[t] = true; }
    if (keep.size() < bl.size()) {
        if (c.frames) { for (int i : {2, 5, 8}) { Bytes& x = c.arrays[i].first; if (x.empty()) continue; int z = c.arrays[i].second; Bytes y; for (u32 t : keep) y += cut(x, z * t, z * t + z); x = y; } }
        else {
            const Bytes D = c.data; Bytes out, at; u32 mask = (u32)align(4 * keep.size() + c.floats, 4);
            for (u32 i = 0; i < c.blocks; ++i) {
                size_t s = get<u32>(c.block_at, 4 * i), e, end = i + 1 < c.blocks ? get<u32>(c.block_at, 4 * i + 4) : D.size(); auto R = track_ranges(D, s, c.mask, c.tracks, e);
                at += raw((u32)out.size()); Bytes x; for (u32 t : keep) x += cut(D, s + 4 * t, s + 4 * t + 4); x += cut(D, s + 4 * c.tracks, s + 4 * c.tracks + c.floats); x = pad_to(x, 4); need(x.size() == mask, "track masks");
                for (u32 t = 0; t < R.size(); ++t) if (kept.at(t)) x += cut(D, R[t].first, R[t].second); if (c.floats) x += cut(D, e, end); out += pad_to(x, 16);
            }
            c.data = out; c.block_at = at; c.mask = mask;
        }
        if (c.marks.size() == bl.size()) { decltype(c.marks) m; for (size_t t = 0; t < bl.size(); ++t) if (kept[t] || !c.marks[t].second.empty()) m.push_back(c.marks[t]); c.marks = m; }
        c.tracks = (u32)keep.size();
    }
    Bytes nb; bool plain = c.bone.empty() && (int)keep.size() == bones; for (size_t i = 0; i < keep.size(); ++i) { int x = M[bl[keep[i]]]; plain = plain && x == (int)i; nb += raw((u16)x); }
    c.bone = plain ? Bytes() : nb; return c;
}

// ---- reading Fallout 4's files ----
Packed::Packed(const Bytes& b) : b(b)
{
    size_t m = b.find("__data__"), a = b.find("__classnames__"); if (m == Bytes::npos || a == Bytes::npos) throw std::runtime_error("not a Havok file");
    at = get<u32>(b, m + 20); u32 l = get<u32>(b, m + 24), g = get<u32>(b, m + 28), v = get<u32>(b, m + 32), names = get<u32>(b, a + 20);
    for (size_t q = at + l; q < at + g; q += 8) { int x = get<int>(b, q); if (x >= 0) link[x] = get<u32>(b, q + 4); }
    for (size_t q = at + g; q < at + v; q += 12) { int x = get<int>(b, q); if (x >= 0) link[x] = get<u32>(b, q + 8); }
    for (size_t q = at + v; q + 11 < b.size(); q += 12) { int x = get<int>(b, q); if (x < 0 || x >= (int)l) break; objects[text_at(b, names + get<u32>(b, q + 8))].push_back(x); }
}
static Quat rotation(const Bytes& b, size_t p, int kind)
{
    double c[4]; int big; bool neg;
    if (kind == 1) { u64 v = 0; for (int i = 4; i >= 0; --i) v = v << 8 | get<u8>(b, p + i); for (int i = 0; i < 3; ++i) c[i] = ((double)(v >> 12 * i & 4095) - 2047) * 0.000345436; big = v >> 36 & 3; neg = v >> 38 & 1; }
    else if (kind == 2) { u16 x[3]; for (int i = 0; i < 3; ++i) { x[i] = get<u16>(b, p + 2 * i); c[i] = ((x[i] & 0x7fff) - 0x3fff) * 0.000043161; } big = (x[1] >> 14 & 2) | (x[0] >> 15 & 1); neg = x[2] >> 15; }
    else if (kind == 5) { Quat q; for (int i = 0; i < 4; ++i) q[i] = get<float>(b, p + 4 * i); return q; }
    else {
        u32 v = get<u32>(b, p); double R = v >> 18 & 1023; R = 1 - (R / 1023) * (R / 1023); double ph = v & 0x3ffff, th = std::floor(std::sqrt(ph)), t = 0; const double pi = 3.14159265358979323846;
        if (th > 0) { t = pi / 4 * (ph - th * th) / th; th = pi / 2 / 511 * th; } double m = std::sqrt(std::max(0., 1 - R * R));
        Quat q = {std::sin(th) * std::cos(t) * m, std::sin(th) * std::sin(t) * m, std::cos(th) * m, R}; for (int i = 0; i < 4; ++i) if (v >> (28 + i) & 1) q[i] = -q[i]; return q;
    }
    double w = std::sqrt(std::max(0., 1 - (c[0] * c[0] + c[1] * c[1] + c[2] * c[2]))); if (neg) w = -w; Quat q; for (int i = 0, k = 0; i < 4; ++i) q[i] = i == big ? w : c[k++]; return q;
}
template <int N> static std::array<double, N> spline(const Bytes& b, size_t knots, int deg, int n, const vector<std::array<double, N>>& cp, double t)
{
    int lo = deg; while (lo < n - 1 && t >= get<u8>(b, knots + lo + 1)) ++lo; vector<std::array<double, N>> D(cp.begin() + (lo - deg), cp.begin() + lo + 1);
    for (int r = 1; r <= deg; ++r) for (int j = deg; j >= r; --j) { double a = get<u8>(b, knots + j + lo - deg), z = get<u8>(b, knots + j + 1 + lo - r), w = z == a ? 0 : (t - a) / (z - a); for (int i = 0; i < N; ++i) D[j][i] = (1 - w) * D[j - 1][i] + w * D[j][i]; }
    return D[deg];
}
Anim::Anim(const Bytes& b)
{
    Packed P(b); bool plain = P.objects.count("hkaLosslessCompressedAnimation") != 0; u32 a = P.objects.at(plain ? "hkaLosslessCompressedAnimation" : "hkaSplineCompressedAnimation").at(0);
    dur = P.u<float>(a + 20); tracks = P.u<int>(a + 24); auto an = P.array(a + 40);
    for (int i = 0; i < an.second; ++i) { auto z = P.array(an.first + 24 * i + 8); for (int j = 0; j < z.second; ++j) marks.push_back({P.u<float>(z.first + 16 * j), P.text(z.first + 16 * j + 8)}); }
    if (plain) {
        pair<u32, int> A[10]; for (int i = 0; i < 10; ++i) A[i] = P.array(a + 56 + 16 * i); n = P.u<int>(a + 216); pose = Pose(n, tracks); int s1 = A[0].second / n, s2 = A[3].second / n;
        for (int t = 0; t < tracks; ++t) for (int f = 0; f < n; ++f) {
            for (int c = 0; c < 3; ++c) { u16 k = P.u<u16>(A[2].first + 8 * t + 2 * c); pose.T(f, t)[c] = (k & 3) == 1 ? P.u<float>(A[1].first + 4 * (k >> 2)) : (k & 3) == 2 ? P.u<float>(A[0].first + 4 * ((k >> 2) + (size_t)f * s1)) : 0; }
            u16 k = P.u<u16>(A[5].first + 2 * t); Quat q = {0, 0, 0, 1}; if (k & 3) { size_t p = (k & 3) == 1 ? A[4].first + 16 * (k >> 2) : A[3].first + 16 * ((k >> 2) + (size_t)f * s2); for (int c = 0; c < 4; ++c) q[c] = P.u<float>(p + 4 * c); } pose.Q(f, t) = q;
        }
    } else {
        n = P.u<int>(a + 56); int blocks = P.u<int>(a + 60), per = P.u<int>(a + 64); u32 mask = P.u<u32>(a + 68), at = P.array(a + 88).first; auto D = P.array(a + 152); Bytes d = cut(b, P.at + D.first, P.at + D.first + D.second); pose = Pose(n, tracks);
        for (int bi = 0; bi < blocks; ++bi) {
            size_t o0 = P.u<u32>(at + 4 * bi), o = o0 + mask; int f0 = bi * (per - 1), frames = std::min(per, n - f0);
            for (int t = 0; t < tracks; ++t) {
                u8 q = get<u8>(d, o0 + 4 * t); int kinds[3] = {q & 3, q >> 2 & 15, q >> 6 & 3};
                for (int w = 0; w < 3; ++w) {
                    u8 fl = get<u8>(d, o0 + 4 * t + 1 + w);
                    if (w == 1) {
                        int k = kinds[1], size = k == 1 ? 5 : k == 2 ? 6 : k == 5 ? 16 : 4, al = k == 1 ? 1 : k == 2 ? 2 : 4;
                        if (fl & 0xf0) {
                            int c = get<u16>(d, o), g = get<u8>(d, o + 2); size_t kn = o + 3; o = align(kn + c + g + 2, al); vector<Quat> cp; for (int i = 0; i <= c; ++i, o += size) cp.push_back(rotation(d, o, k));
                            for (int f = 0; f < frames; ++f) { Quat v = spline<4>(d, kn, g, c + 1, cp, f); double m = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]); for (double& x : v) x /= m; pose.Q(f0 + f, t) = v; }
                        } else { Quat v = {0, 0, 0, 1}; if (fl & 15) { o = align(o, al); v = rotation(d, o, k); o += size; } for (int f = 0; f < frames; ++f) pose.Q(f0 + f, t) = v; }
                        o = align(o, 4); continue;
                    }
                    Vec fixed = {0, 0, 0}, low{}, high{}; int moving = 0;
                    if (fl & 0xf0) {
                        int c = get<u16>(d, o), g = get<u8>(d, o + 2); size_t kn = o + 3; o = align(kn + c + g + 2, 4); int axis[3];
                        for (int i = 0; i < 3; ++i) if (fl & 16 << i) { axis[moving] = i; low[moving] = get<float>(d, o); high[moving++] = get<float>(d, o + 4); o += 8; } else if (fl & 1 << i) { fixed[i] = get<float>(d, o); o += 4; }
                        vector<Vec> cp; for (int i = 0; i <= c; ++i) { Vec v{}; for (int m = 0; m < moving; ++m) { double x = kinds[w] ? get<u16>(d, o) / 65535. : get<u8>(d, o) / 255.; o += kinds[w] ? 2 : 1; v[m] = low[m] + (high[m] - low[m]) * x; } cp.push_back(v); }
                        if (!w) for (int f = 0; f < frames; ++f) { Vec v = spline<3>(d, kn, g, c + 1, cp, f), r = fixed; for (int m = 0; m < moving; ++m) r[axis[m]] = v[m]; pose.T(f0 + f, t) = r; }
                    } else { for (int i = 0; i < 3; ++i) if (fl & 1 << i) { fixed[i] = get<float>(d, o); o += 4; } if (!w) for (int f = 0; f < frames; ++f) pose.T(f0 + f, t) = fixed; }
                    o = align(o, 4);
                }
            }
        }
    }
    u32 bi = P.objects.at("hkaAnimationBinding").at(0); auto x = P.array(bi + 32); for (int i = 0; i < x.second; ++i) bone.push_back(P.u<short>(x.first + 2 * i)); if (bone.empty()) for (int i = 0; i < tracks; ++i) bone.push_back(i);
    hint = P.u<u8>(bi + 80);
    auto m = P.objects.find("hkaDefaultAnimatedReferenceFrame"); if (m != P.objects.end()) { auto p = P.array(m->second.at(0) + 0x48); if (p.second > 0) for (int c = 0; c < 3; ++c) travel[c] = P.u<float>(p.first + 16 * (p.second - 1) + 4 * c); }
}
Skeleton::Skeleton(const Bytes& b)
{
    Packed P(b); u32 a = P.objects.at("hkaSkeleton").at(0); auto p = P.array(a + 24); for (int i = 0; i < p.second; ++i) parent.push_back(P.u<short>(p.first + 2 * i));
    p = P.array(a + 40); for (int i = 0; i < p.second; ++i) names.push_back(P.text(p.first + 16 * i));
    p = P.array(a + 56); for (int i = 0; i < p.second; ++i) { Vec v; Quat q; for (int c = 0; c < 3; ++c) v[c] = P.u<float>(p.first + 48 * i + 4 * c); for (int c = 0; c < 4; ++c) q[c] = P.u<float>(p.first + 48 * i + 16 + 4 * c); t.push_back(v); this->q.push_back(q); }
}
