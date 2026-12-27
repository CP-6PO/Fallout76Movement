// Fallout 4's behaviour graphs: adding 76's eight-way movement to the player's copy of the game's own files.
#pragma once
#include "games.h"
const string kGraphs = "meshes/actors/character/behaviors/";
map<string, Bytes> build_graphs(const Game& fallout4);
