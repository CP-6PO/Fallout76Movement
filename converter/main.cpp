// Fallout 76 Movement converter. Reads your own copies of Fallout 76 and Fallout 4 and writes the mod's animations.
// Neither game is changed. Part of Fallout 76 Movement by darkfire14. Written with Claude.
#include "build.h"
#include <atomic>
#include <iostream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

static const char* const kArchive = "Fallout76Movement - Main.ba2";
static const char* const kFormat = "2";                                         // the plugin checks this, so an old conversion isn't used with a new version
static bool g_ask = true;

static void say(const string& s) { fwrite(s.data(), 1, s.size(), stdout); fputc('\n', stdout); fflush(stdout); }
static fs::path own_folder()
{
#ifdef _WIN32
    wchar_t b[32768]; DWORD n = GetModuleFileNameW(0, b, 32768); return fs::path(std::wstring(b, n)).parent_path();
#else
    return fs::canonical("/proc/self/exe").parent_path();
#endif
}
static fs::path choose(const string& game)
{
#ifdef _WIN32
    std::wstring title = L"Where is " + fs::u8path(game).wstring() + L" installed? Choose its folder."; wchar_t name[MAX_PATH]; BROWSEINFOW i = {}; i.pszDisplayName = name; i.lpszTitle = title.c_str(); i.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
    PIDLIST_ABSOLUTE p = SHBrowseForFolderW(&i); if (!p) return {}; wchar_t path[MAX_PATH]; bool ok = SHGetPathFromIDListW(p, path); CoTaskMemFree(p); return ok ? fs::path(path) : fs::path();
#else
    (void)game; return {};
#endif
}
static fs::path locate(int game, const fs::path& given)
{
    const string name = game == 4 ? "Fallout 4" : "Fallout 76"; fs::path p = given.empty() ? find_game(game) : data_folder(game, given);
    if (p.empty() && !given.empty()) throw Problem(name + "'s animations weren't found in:\n  " + given.u8string());
    while (p.empty()) {
        if (!g_ask) throw Problem(name + " wasn't found.");
        say("\n" + name + " wasn't found by itself. Please choose its folder."); fs::path c = choose(name); if (c.empty()) throw Problem("No folder was chosen for " + name + ". You need both games installed.");
        p = data_folder(game, c); if (p.empty()) say("That folder doesn't have " + name + "'s animations in it. It should have a Data folder with \"" + (game == 4 ? "Fallout4" : "SeventySix") + " - Animations.ba2\".");
    }
    say(name + ": " + p.u8string()); return p;
}
static fs::path mod_folder(const fs::path& given)                               // where the mod's own plugin file is
{
    std::error_code e; vector<fs::path> look; if (!given.empty()) look = {given}; else { fs::path p = own_folder(); for (int i = 0; i < 5; ++i) { look.push_back(p); if (p == p.parent_path()) break; p = p.parent_path(); } }
    for (auto& p : look) if (fs::is_regular_file(p / "Fallout76Movement.esp", e)) return p;
    if (!given.empty()) return given;
    throw Problem("The mod's own files (Fallout76Movement.esp) aren't near this converter.\nInstall the whole mod first, then run the converter from inside the installed mod's folder:\n  Tools\\Fallout 76 Movement Converter");
}
static void replace_file(const fs::path& from, const fs::path& to)
{
    std::error_code e;
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) e = std::error_code((int)GetLastError(), std::system_category());
#else
    fs::rename(from, to, e);
#endif
    if (e) { std::error_code x; fs::remove(from, x); throw Problem("This file is in use, so it can't be replaced:\n  " + to.u8string() + "\nClose Fallout 4, then run this again."); }
}

static vector<Result> run_all(const vector<Job>& jobs)
{
    vector<Result> out(jobs.size()); std::atomic<size_t> next{0}, done{0}; std::atomic<bool> stop{false}; std::mutex m; std::exception_ptr wrong; vector<std::thread> t; unsigned n = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    for (unsigned i = 0; i < n; ++i) t.emplace_back([&] {
        for (size_t k; !stop && (k = next++) < jobs.size(); ++done) try { out[k] = jobs[k](); } catch (...) { std::lock_guard<std::mutex> h(m); if (!wrong) wrong = std::current_exception(); stop = true; }
    });
    for (int last = -1; done < jobs.size() && !stop;) { int p = (int)(done * 100 / jobs.size()); if (p != last) { printf("\rConverting animations... %d%%", p); fflush(stdout); last = p; } std::this_thread::sleep_for(std::chrono::milliseconds(50)); }
    for (auto& x : t) x.join(); if (wrong) { say(""); std::rethrow_exception(wrong); } say("\rConverting animations... 100%"); return out;
}
static void convert(const map<string, fs::path>& o, const vector<fs::path>& also)
{
    auto given = [&](const char* k) { auto i = o.find(k); return i == o.end() ? fs::path() : i->second; };
    fs::path mod = mod_folder(given("--out")), d4 = locate(4, given("--fo4")), d7 = locate(76, given("--fo76")); say("");
    say("Reading both games..."); Game g4, g7; open_fallout4(g4, d4); open_fallout76(g7, d7); vector<string> lists; for (auto& a : also) { auto x = g4.add(a, true); lists.insert(lists.end(), x.begin(), x.end()); say("Also using the animation lists in: " + a.filename().u8string()); }
    Build build(g4, g7); auto jobs = build.jobs(); auto results = run_all(jobs);
    say("Putting it together..."); auto files = build.assemble(results, lists); auto bad = check(files); if (!bad.empty()) throw std::logic_error("the finished files failed their check: " + bad[0]);
    fs::path out = mod / kArchive, part = mod / "Fallout76Movement.part", mark = mod / "F4SE" / "Plugins" / "Fallout76Movement.converted"; std::error_code e;
    fs::remove(mark, e); write_archive(files, part);
    {   // read the archive back before it replaces anything
        Game back; back.add(part); for (auto& f : files) if (back.get(f.first) != f.second) throw Problem("The result was damaged while being written. Is the drive full or failing?\n  " + part.u8string());
    }
    replace_file(part, out); fs::create_directories(mark.parent_path(), e); FILE* f = fopen(mark.string().c_str(), "wb");
#ifdef _WIN32
    if (!f) f = _wfopen(mark.c_str(), L"wb");
#endif
    if (!f) throw Problem("This file can't be written:\n  " + mark.u8string()); fputs(kFormat, f); fclose(f);
    say("\nDone. " + std::to_string(files.size()) + " files were made and checked:\n  " + out.u8string() + "\n\nStart Fallout 4 the way you normally do. Please don't share the converted file: it's made from Bethesda's animations.");
}

static int start(vector<string> args)
{
    say("Fallout 76 Movement converter\nMakes the mod's animations from your own copies of Fallout 76 and Fallout 4.\nNeither game is changed.\n");
    int code = 0; bool quiet = std::find(args.begin(), args.end(), "--quiet") != args.end(); g_ask = !quiet;
    try {
        map<string, fs::path> o; vector<fs::path> also;
        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i] == "--quiet") continue;
            if ((args[i] != "--fo4" && args[i] != "--fo76" && args[i] != "--out" && args[i] != "--also") || i + 1 >= args.size()) throw Problem("Usage: Convert.exe [--fo4 folder] [--fo76 folder] [--out mod folder] [--also \"weapon mod - Main.ba2\"] [--quiet]");
            fs::path p = fs::u8path(args[i + 1]); if (args[i] == "--also") also.push_back(p); else o[args[i]] = p; ++i;
        }
        convert(o, also);
    } catch (const Problem& e) { say(string("\nIt didn't work:\n") + e.what()); code = 1; }
    catch (const std::bad_alloc&) { say("\nIt didn't work: this PC ran out of memory. Close some programs and try again."); code = 1; }
    catch (const std::exception& e) { say(string("\nIt didn't work, and this may be the converter's own fault: ") + e.what() + "\nLet Steam verify both games' files and try again. If it still happens, report this message on the mod's page."); code = 2; }
    if (!quiet) { say("\nPress Enter to close this window."); getchar(); }
    return code;
}
int main(int argc, char** argv)
{
    vector<string> args;
#ifdef _WIN32
    (void)argc; (void)argv; SetConsoleOutputCP(CP_UTF8); SetConsoleTitleW(L"Fallout 76 Movement converter"); OleInitialize(0); int n; LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n); for (int i = 1; i < n; ++i) args.push_back(fs::path(a[i]).u8string()); LocalFree(a);
#else
    args.assign(argv + 1, argv + argc);
#endif
    return start(args);
}
