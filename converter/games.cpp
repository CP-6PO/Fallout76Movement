#include "games.h"
#include "miniz.h"
#ifdef _WIN32
#include <windows.h>
#endif

Bytes unpack(const Bytes& packed, size_t size)
{
    Bytes out(size, '\0'); mz_ulong n = (mz_ulong)size;
    if (mz_uncompress((u8*)&out[0], &n, (const u8*)packed.data(), (mz_ulong)packed.size()) != MZ_OK || n != size) throw std::runtime_error("damaged compressed data");
    return out;
}
Bytes pack(const Bytes& data)
{
    mz_ulong n = mz_compressBound((mz_ulong)data.size()); Bytes out(n, '\0');
    if (mz_compress2((u8*)&out[0], &n, (const u8*)data.data(), (mz_ulong)data.size(), 6) != MZ_OK) throw std::runtime_error("compression failed");
    out.resize(n); return out;
}

// ---- files ----
static std::shared_ptr<FILE> open_file(const fs::path& p, bool write = false)
{
#ifdef _WIN32
    FILE* f = _wfopen(p.c_str(), write ? L"wb" : L"rb");
#else
    FILE* f = fopen(p.c_str(), write ? "wb" : "rb");
#endif
    return std::shared_ptr<FILE>(f, [](FILE* f) { if (f) fclose(f); });
}
static void seek(FILE* f, u64 at)
{
#ifdef _WIN32
    _fseeki64(f, (long long)at, SEEK_SET);
#else
    fseeko(f, (off_t)at, SEEK_SET);
#endif
}
static Bytes read_at(FILE* f, u64 at, size_t n)
{
    Bytes b(n, '\0'); seek(f, at); if (fread(&b[0], 1, n, f) != n) throw std::runtime_error("a game file is shorter than it should be"); return b;
}

vector<string> Game::add(const fs::path& path, bool lists_only)
{
    vector<string> found;
    try {
        auto f = open_file(path); if (!f) throw std::runtime_error("can't open");
        Bytes h = read_at(f.get(), 0, 24);
        if (h.compare(0, 4, "BTDX")) throw std::runtime_error("not an archive");
        if (h.compare(8, 4, "GNRL")) return found;                              // textures: nothing for us
        u32 count = ::get<u32>(h, 12); u64 names = ::get<u64>(h, 16), size = fs::file_size(path);
        Bytes table = read_at(f.get(), 24, 36 * (size_t)count), block = read_at(f.get(), names, (size_t)(size - names));
        int id = (int)files.size(); files.push_back(path); size_t p = 0;
        for (u32 i = 0; i < count; ++i) {
            u16 n = ::get<u16>(block, p); string name = swap_slashes(lower(cut(block, p + 2, p + 2 + n)), '\\', '/'); p += 2 + n;
            bool want = lists_only ? starts(name, "meshes/animtextdata/animationoffsets/") || starts(name, "meshes/animtextdata/animationfiledata/")
                                   : starts(name, "meshes/actors/character/") || starts(name, "meshes/actors/powerarmor/") || starts(name, "meshes/animtextdata/");
            if (!want) continue;
            index[name] = {id, ::get<u64>(table, 36 * i + 16), ::get<u32>(table, 36 * i + 24), ::get<u32>(table, 36 * i + 28)}; found.push_back(name);
        }
    } catch (const std::exception&) {
        throw Problem("This file couldn't be read, so it may be damaged:\n  " + path.u8string() + "\nLet Steam verify the game's files, then try again.");
    }
    return found;
}
Bytes Game::get(const string& name) const
{
    auto it = index.find(name); if (it == index.end()) throw std::out_of_range("no file called " + name);
    const Entry& e = it->second; Bytes b;
    {
        std::lock_guard<std::mutex> hold(lock); auto& f = open[e.file]; if (!f) f = open_file(files[e.file]);
        if (!f) throw Problem("This file can't be opened any more:\n  " + files[e.file].u8string());
        b = read_at(f.get(), e.offset, e.packed ? e.packed : e.size);
    }
    if (!e.packed) return b;
    try { return unpack(b, e.size); } catch (const std::exception&) { throw Problem("Part of this file is damaged:\n  " + files[e.file].u8string() + "\nLet Steam verify the game's files, then try again."); }
}
vector<string> Game::names(const string& start) const
{
    vector<string> r; for (auto it = index.lower_bound(start); it != index.end() && starts(it->first, start); ++it) r.push_back(it->first); return r;
}

static vector<string> archives(const fs::path& data)
{
    vector<string> r; for (auto& e : fs::directory_iterator(data)) { string n = e.path().filename().u8string(); if (ends(lower(n), ".ba2")) r.push_back(n); }
    std::sort(r.begin(), r.end()); return r;
}
void open_fallout4(Game& g, const fs::path& data)
{
    // the game's own archives only: mods in the Data folder must not end up in the result
    g.folder = data; auto all = archives(data);
    for (auto& n : all) if (starts(n, "DLC") && ends(n, "- Main.ba2")) g.add(data / fs::u8path(n));
    for (auto& n : all) if (starts(n, "cc") && n.size() > 9 && n.compare(5, 3, "FO4") == 0 && ends(n, "- Main.ba2")) g.add(data / fs::u8path(n));
    for (const char* n : {"Fallout4 - Startup.ba2", "Fallout4 - MeshesExtra.ba2", "Fallout4 - Meshes.ba2", "Fallout4 - Animations.ba2"})
        if (std::find(all.begin(), all.end(), n) != all.end()) g.add(data / n);
}
void open_fallout76(Game& g, const fs::path& data)
{
    g.folder = data; auto all = archives(data);
    for (const char* n : {"Animations", "Meshes", "MeshesExtra", "Startup"}) { string s = string("SeventySix - ") + n + ".ba2"; if (std::find(all.begin(), all.end(), s) != all.end()) g.add(data / s); }
    for (auto& n : all) if (starts(n, "SeventySix - ") && n.size() > 13 && isdigit((u8)n[13]) && (ends(n, "Update.ba2") || ends(n, "UpdateMain.ba2") || ends(n, "UpdateStream.ba2"))) g.add(data / fs::u8path(n));
}

static u32 crc_step(u32 c, u8 x)
{
    static const vector<u32> t = [] { vector<u32> t(256); for (u32 i = 0; i < 256; ++i) { u32 c = i; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); t[i] = c; } return t; }();
    return c >> 8 ^ t[(c ^ x) & 255];
}
static u32 crc(const string& s) { u32 c = 0; for (u8 x : s) c = crc_step(c, x); return c; }

void write_archive(const map<string, Bytes>& files, const fs::path& out)
{
    auto f = open_file(out, true); if (!f) throw Problem("This file can't be written:\n  " + out.u8string() + "\nClose Fallout 4 and your mod manager's game window, then try again.");
    Bytes table; u64 at = 24 + 36 * (u64)files.size(); bool ok = true;
    auto put = [&](const Bytes& b) { ok = ok && fwrite(b.data(), 1, b.size(), f.get()) == b.size(); };
    put(zeros((size_t)at));
    for (auto& x : files) {
        Bytes z = pack(x.second); bool plain = z.size() >= x.second.size(); put(plain ? x.second : z);
        string n = swap_slashes(lower(x.first), '/', '\\'); size_t s = n.rfind('\\'), e = n.rfind('.'); string ext = (n.substr(e + 1) + string(4, '\0')).substr(0, 4);
        table += raw(crc(n.substr(s + 1, e - s - 1))) + ext + raw(crc(n.substr(0, s))) + raw<u32>(0x00100100) + raw<u64>(at) + raw<u32>(plain ? 0 : (u32)z.size()) + raw<u32>((u32)x.second.size()) + raw<u32>(0xBAADF00D);
        at += plain ? x.second.size() : z.size();
    }
    for (auto& x : files) put(raw<u16>((u16)x.first.size()) + swap_slashes(x.first, '/', '\\'));
    seek(f.get(), 0); put(string("BTDX") + raw<u32>(1) + "GNRL" + raw<u32>((u32)files.size()) + raw<u64>(at) + table);
    ok = fflush(f.get()) == 0 && ok;
    if (!ok) throw Problem("The result couldn't be written. Is the drive full?\n  " + out.u8string());
}

// ---- where the games are ----
#ifdef _WIN32
static vector<fs::path> registry(const wchar_t* key, const wchar_t* value)
{
    vector<fs::path> r;
    for (HKEY hive : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER})
        for (DWORD view : {KEY_WOW64_32KEY, KEY_WOW64_64KEY}) {
            HKEY k; if (RegOpenKeyExW(hive, key, 0, KEY_READ | view, &k)) continue;
            wchar_t b[1024]; DWORD n = sizeof b - 2, type; memset(b, 0, sizeof b);
            if (!RegQueryValueExW(k, value, 0, &type, (BYTE*)b, &n) && type == REG_SZ && *b) r.push_back(b);
            RegCloseKey(k);
        }
    return r;
}
#endif
fs::path data_folder(int game, fs::path given)
{
    std::error_code e; const char* file = game == 4 ? "Fallout4 - Animations.ba2" : "SeventySix - Animations.ba2";
    for (fs::path sub : {fs::path("Data"), fs::path("Content") / "Data", fs::path()}) { fs::path p = sub.empty() ? given : given / sub; if (fs::is_regular_file(p / file, e)) return p; }
    return {};
}
fs::path find_game(int game)
{
    vector<fs::path> look;
#ifdef _WIN32
    fs::path name = game == 4 ? "Fallout 4" : "Fallout76";
    for (auto key : game == 4 ? vector<const wchar_t*>{L"SOFTWARE\\Bethesda Softworks\\Fallout4"} : vector<const wchar_t*>{L"SOFTWARE\\Bethesda Softworks\\Fallout76", L"SOFTWARE\\Bethesda Softworks\\Fallout 76"})
        for (auto& p : registry(key, L"Installed Path")) look.push_back(p);
    vector<fs::path> steam = registry(L"SOFTWARE\\Valve\\Steam", L"InstallPath"); for (auto& p : registry(L"SOFTWARE\\Valve\\Steam", L"SteamPath")) steam.push_back(p);
    steam.push_back("C:\\Program Files (x86)\\Steam");
    for (auto& s : steam) {
        look.push_back(s / "steamapps" / "common" / name);
        std::error_code e; fs::path list = s / "steamapps" / "libraryfolders.vdf"; if (!fs::is_regular_file(list, e)) continue;
        auto f = open_file(list); if (!f) continue; Bytes t = read_at(f.get(), 0, (size_t)fs::file_size(list, e));
        for (size_t p = 0; (p = t.find("\"path\"", p)) != Bytes::npos;) {
            size_t a = t.find('"', p + 6); if (a == Bytes::npos) break; size_t b = t.find('"', a + 1); if (b == Bytes::npos) break;
            string v = t.substr(a + 1, b - a - 1), o; for (size_t i = 0; i < v.size(); ++i) { o += v[i]; if (v[i] == '\\' && i + 1 < v.size() && v[i + 1] == '\\') ++i; }
            look.push_back(fs::u8path(o) / "steamapps" / "common" / name); p = b;
        }
    }
    DWORD drives = GetLogicalDrives();
    for (int d = 2; d < 26; ++d) if (drives >> d & 1) {
        fs::path r = string(1, (char)('A' + d)) + ":\\"; if (GetDriveTypeW(r.c_str()) != DRIVE_FIXED) continue;
        look.push_back(r / "SteamLibrary" / "steamapps" / "common" / name); look.push_back(r / "Steam" / "steamapps" / "common" / name);
        look.push_back(r / "XboxGames" / (game == 4 ? "Fallout 4" : "Fallout 76"));
    }
#endif
    for (auto& p : look) { fs::path f = data_folder(game, p); if (!f.empty()) return f; }
    return {};
}

// ---- Fallout4.esm ----
static vector<pair<string, Bytes>> parts(const Bytes& b)
{
    vector<pair<string, Bytes>> r; size_t p = 0, big = 0;
    while (p + 6 <= b.size()) {
        string kind = b.substr(p, 4); size_t n = get<u16>(b, p + 4); p += 6;
        if (kind == "XXXX") { big = get<u32>(b, p); p += n; continue; }
        if (big) { n = big; big = 0; }
        r.push_back({kind, cut(b, p, p + n)}); p += n;
    }
    return r;
}
map<u32, vector<Graph>> read_graphs(const fs::path& data)
{
    fs::path path = data / "Fallout4.esm"; auto f = open_file(path); if (!f) throw Problem("Fallout4.esm wasn't found in:\n  " + data.u8string());
    map<u32, string> words; map<u32, vector<pair<string, Bytes>>> races;
    try {
        u64 size = fs::file_size(path), p = 24 + (u64)get<u32>(read_at(f.get(), 0, 24), 4);
        while (p < size) {
            Bytes h = read_at(f.get(), p, 24); u64 n = get<u32>(h, 4); string kind = h.substr(8, 4);
            if (h.compare(0, 4, "GRUP") || n < 24) throw std::runtime_error("not a group");
            if (kind == "KYWD" || kind == "RACE") {
                Bytes g = read_at(f.get(), p + 24, (size_t)(n - 24)); size_t q = 0;
                while (q < g.size()) {
                    u32 z = get<u32>(g, q + 4), flags = get<u32>(g, q + 8), id = get<u32>(g, q + 12);
                    if (kind == "KYWD" || id == kHuman || id == kPowerArmor) {
                        Bytes b = cut(g, q + 24, q + 24 + z); if (flags & 0x40000) b = unpack(b.substr(4), get<u32>(b, 0));
                        auto s = parts(b);
                        if (kind == "RACE") races[id] = s;
                        else for (auto& x : s) if (x.first == "EDID") { words[id] = x.second.c_str(); break; }
                    }
                    q += 24 + z;
                }
            }
            p += n;
        }
    } catch (const std::exception&) { races.clear(); }
    if (!races.count(kHuman) || !races.count(kPowerArmor)) throw Problem("Fallout4.esm doesn't look like the original. Let Steam verify Fallout 4's files, then try again.");
    map<u32, vector<Graph>> out;
    for (auto& r : races) {
        Graph g;
        for (auto& x : r.second) {
            const Bytes& v = x.second;
            if (x.first == "SAKD") g.flavors.push_back(words[get<u32>(v, 0)]);
            else if (x.first == "SGNM") g.behavior = v.c_str();
            else if (x.first == "SAPT") g.paths.push_back(v.c_str());
            else if (x.first == "SRAF") {
                if ((u8)v.at(0) < 2 && v.at(2) == 0 && !g.paths.empty()) {              // movement or weapon, third person
                    string all; for (auto& p : g.paths) all += (all.empty() ? "" : "|") + p;
                    if (g.paths.size() > 1) all = lower(all);
                    g.id = std::to_string((u64)crc(all) << 32 | crc(lower(g.behavior))); out[r.first].push_back(g);
                }
                g.flavors.clear(); g.paths.clear();
            }
        }
    }
    return out;
}
