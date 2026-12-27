// The game's own lists beside the animations: how fast each graph moves, how far each clip travels and when its events fire.
#pragma once
#include "motion.h"
const string kLists = "meshes/animtextdata/";
struct Pace { double speed, v[2]; }; typedef map<string, Pace> Paces;           // by direction
Bytes speed_list(const Bytes& old, const Paces& walk, const Paces& jog, const Paces& run);
Bytes travel_entry(const Taken& t);
Bytes replace_travel(const Bytes& d, size_t at, const map<string, Bytes>& entries);     // empty if nothing in it changed
vector<pair<string, size_t>> packed_travel_lists(const Bytes& single);
