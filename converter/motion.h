// The movement itself: blending 76's clips into the directions Fallout 4 needs, keeping feet planted, storing the result.
#pragma once
#include "games.h"
#include "havok.h"

const string kPeople = "meshes/actors/character/animations/", kArmor = "meshes/actors/powerarmor/animations/";
const string kPeopleFirst = "meshes/actors/character/_1stperson/animations/", kArmorFirst = "meshes/actors/powerarmor/_1stperson/animations/";
struct Direction { const char* name; int degrees; };                            // 76's name for each direction of the ring, and the way it goes
const Direction kDirections[] = {{"000", 0}, {"045", 45}, {"090", 90}, {"140", 135}, {"130", 140}, {"180", 180}, {"225", 225}, {"270", 270}, {"320", 310}, {"310", 315}};
const double kPlant = .85;                                                      // where in the cycle Fallout 4's gun clips land the left foot

struct Cycle {                                                                  // a walking or running cycle
    Pose pose; double v[2] = {0, 0}, dur = 0; double left = -1, right = -1;     // velocity, and when each foot lands (as a fraction)
    Clip from; double speed() const { return std::hypot(v[0], v[1]); }
};
typedef map<string, Cycle> Ring;
struct Taken { Bytes file; double dur; vector<Mark> marks; bool moves; vector<std::array<float, 4>> path; };

struct Body {                                                                   // a skeleton in both games, and what's done with it
    string root; const Game &g4, &g7; Skeleton skel; vector<int> map76, helpers, props, upper; std::map<string, int> ix;
    Body(const string& root, const Game& g4, const Game& g7);
    int bones() const { return (int)skel.names.size(); }
    Clip clip76(const string& path) const { return convert(g7.get(path), map76, bones()); }
    Pose spread(const Anim& a) const;                                           // a clip's own tracks laid over the resting skeleton
    Cycle cycle76(const string& path, const double* feet = 0) const;            // throws NoSteps if the clip has no footsteps and none are given
    Cycle cycle4(const string& path) const;
    Cycle mix(const Cycle& x, const Cycle& y, double degrees) const;            // the cycle between x and y that goes this way
    Ring ring(const Ring& own, double plant) const;                             // ten directions from 76's eight
    Bytes fit(const Cycle& c, const Cycle& x, const double* v, bool legs_only) const;       // c in the place of Fallout 4's clip x
    Bytes loose(const Cycle& c, double speed, double* v) const;                 // c on its own; speed 0 keeps its own, v gets the result
    Taken take(const string& source, const Bytes& base, bool find_feet, bool landing) const;
private:
    void world(const Pose& p, vector<Vec>& w, vector<Quat>& r) const;
    void plant(Pose& p, const Pose& a, const Pose& b, double t) const;
    void under(Pose& p, const Pose& x) const;
};
struct NoSteps : std::runtime_error { using std::runtime_error::runtime_error; };
Cycle shift(const Cycle& c, double left);
Bytes store(const Clip& from, const Pose& p, const vector<Mark>& marks);
