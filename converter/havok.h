// Havok files: Fallout 76's tagged clips, Fallout 4's packed ones, and moving a clip between the two skeletons.
#pragma once
#include "common.h"
#include <array>

typedef std::array<double, 3> Vec; typedef std::array<double, 4> Quat;          // quaternions are x, y, z, w
struct Pose {                                                                   // a position and rotation for each bone in each frame
    int n = 0, bones = 0; vector<Vec> t; vector<Quat> q;
    Pose() {} Pose(int n, int bones) : n(n), bones(bones), t((size_t)n * bones), q((size_t)n * bones) {}
    Vec& T(int f, int b) { return t[(size_t)f * bones + b]; } const Vec& T(int f, int b) const { return t[(size_t)f * bones + b]; }
    Quat& Q(int f, int b) { return q[(size_t)f * bones + b]; } const Quat& Q(int f, int b) const { return q[(size_t)f * bones + b]; }
};
typedef pair<double, string> Mark;                                              // an event: when, and what

struct Clip {                                                                   // everything in a clip file, still compressed
    bool frames = false; vector<pair<Bytes, int>> arrays;                       // stored as plain frames: ten arrays and their item sizes
    float dur = 0; u32 tracks = 0, floats = 0, count = 0, blocks = 0, per_block = 0, mask = 0; float block_time = 0, block_inverse = 0, frame_time = 0;
    Bytes block_at, float_at, trans_at, floats_at, data;
    vector<pair<string, vector<pair<float, string>>>> marks;
    Bytes bone, slots; u8 hint = 0; string skeleton = "Root";
    bool moves = false; Bytes up; float path_time = 0; Bytes path;              // how far the clip travels
};
Clip read_clip76(const Bytes& d);
Bytes write_clip4(const Clip& c);
Clip convert(const Bytes& d, const vector<int>& bone, int bones);               // bone: Fallout 4's for each of 76's, -1 for none
typedef pair<size_t, size_t> Range;
vector<Range> track_ranges(const Bytes& d, size_t block, u32 mask, u32 tracks, size_t& end);
inline vector<u16> bone_list(const Clip& c) { vector<u16> r(c.bone.size() / 2); for (size_t i = 0; i < r.size(); ++i) r[i] = get<u16>(c.bone, 2 * i); return r; }

struct Packed {                                                                 // the bones of a Fallout 4 file: where things are and what points where
    const Bytes& b; size_t at; map<u32, u32> link; map<string, vector<u32>> objects;
    explicit Packed(const Bytes& b);
    template <class T> T u(size_t p) const { return get<T>(b, at + p); }
    pair<u32, int> array(u32 p) const { auto i = link.find(p); return {i == link.end() ? 0 : i->second, u<int>(p + 8)}; }
    string text(u32 p) const { auto i = link.find(p); return i == link.end() ? "" : text_at(b, at + i->second); }
};
struct Anim {                                                                   // a Fallout 4 clip, unpacked
    float dur; int n, tracks; Pose pose; vector<int> bone; vector<Mark> marks; int hint; Vec travel{};
    explicit Anim(const Bytes& b);
    int track(int bone_index) const { for (size_t i = 0; i < bone.size(); ++i) if (bone[i] == bone_index) return (int)i; return -1; }
};
struct Skeleton { vector<string> names; vector<int> parent; vector<Vec> t; vector<Quat> q; explicit Skeleton(const Bytes& b); };
vector<string> bones76(const Bytes& d);
