// The whole build: independent jobs that can run side by side, and a last step that ties them together.
#pragma once
#include "lists.h"
struct Result { map<string, Bytes> files, travel; map<string, string> moved; map<string, Paces> paces; };
typedef std::function<Result()> Job;
struct Build {
    const Game &g4, &g7; Body people, armor, people_first, armor_first;
    Build(const Game& g4, const Game& g7);
    vector<Job> jobs() const;                                                   // throws Problem if either game lacks something
    map<string, Bytes> assemble(vector<Result>& results, const vector<string>& other_lists) const;
};
vector<string> check(const map<string, Bytes>& files);                          // what's wrong with the finished files; empty if nothing
