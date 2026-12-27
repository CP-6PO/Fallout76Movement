// The two games: where they are, their archives, and which folders each animation graph searches.
#pragma once
#include "common.h"
#include <memory>
#include <mutex>

struct Game {
    struct Entry { int file; u64 offset; u32 packed, size; };
    fs::path folder; vector<fs::path> files; map<string, Entry> index;
    bool has(const string& name) const { return index.count(name) != 0; }
    Bytes get(const string& name) const;
    vector<string> names(const string& start) const;
    vector<string> add(const fs::path& archive, bool lists_only = false);      // returns the names it brought
private:
    mutable std::mutex lock; mutable map<int, std::shared_ptr<FILE>> open;
};
fs::path data_folder(int game, fs::path given);                                // 4 or 76; empty if it isn't there
fs::path find_game(int game);
void open_fallout4(Game& g, const fs::path& data);
void open_fallout76(Game& g, const fs::path& data);
void write_archive(const map<string, Bytes>& files, const fs::path& out);

const u32 kHuman = 0x166729, kPowerArmor = 0x01D31E;
struct Graph {                                                                  // one behaviour of a race, when it's used and where it looks for clips
    vector<string> flavors, paths; string behavior; string id;
    bool flavor(const string& f) const { return std::find(flavors.begin(), flavors.end(), f) != flavors.end(); }
};
map<u32, vector<Graph>> read_graphs(const fs::path& data);
inline string in_meshes(const string& path) { return "meshes/" + swap_slashes(lower(path), '\\', '/'); }
