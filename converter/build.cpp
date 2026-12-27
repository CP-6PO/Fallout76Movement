#include "build.h"
#include "graphs.h"
#include "recipe.h"

static const char* const kOwn[] = {"000", "045", "130", "140", "180", "225", "310", "320"};     // the directions 76 has clips for
static const char *const kGaits[] = {"Walk", "Jog", "Run", "SneakWalk", "SneakRun"}, *const kSides[] = {"Right", "Backward", "Left"}, *const kParts[] = {"", "Fall", "Land"};
static const string kNeutral = kPeople + "mt/neutral/", kLimp = kPeople + "mt/injured/right/";

Build::Build(const Game& g4, const Game& g7) : g4(g4), g7(g7), people(kPeople, g4, g7), armor(kArmor, g4, g7), people_first(kPeopleFirst, g4, g7), armor_first(kArmorFirst, g4, g7) {}

// ---- finding 76's clips ----
static string pick(const Game& g7, const vector<string>& folders, const string& gait, const string& stance, string way)
{
    for (auto& f : folders) for (string w : {way, way == "000" ? way : way.substr(way.find_first_not_of('0'))}) { string p = f + gait + w + stance + ".hkx"; if (g7.has(p)) return p; }      // 45 is also written 045
    return "";
}
// a whole ring; the few clips without footsteps borrow the timing of a twin
static Ring ring(const Body& b, const vector<string>& folders, const string& gait, const string& stance, const vector<string>& twins, bool folder_first, bool own_start)
{
    Ring own;
    for (string way : kOwn) {
        string p = pick(b.g7, folders, gait, stance, way); if (p.empty()) throw Problem("Fallout 76 no longer has the clip " + gait + way + stance + " in " + folders[0] + ", so this converter needs an update.");
        try { own[way] = b.cycle76(p); continue; } catch (const NoSteps&) {}
        vector<string> look; const vector<string> stances = {"ready", "relaxed"};
        if (folder_first) { for (auto& t : twins) for (auto& s : stances) look.push_back(pick(b.g7, {t}, gait, s, way)); } else for (auto& s : stances) for (auto& t : twins) look.push_back(pick(b.g7, {t}, gait, s, way));
        bool found = false;
        for (auto& q : look) if (!q.empty() && !found) { try { Cycle t = b.cycle76(q); double feet[] = {t.left, t.right}; own[way] = b.cycle76(p, feet); found = true; } catch (const NoSteps&) {} }
        need(found, "a movement clip without footsteps");
    }
    double start = own_start ? own.at("000").left : kPlant; return b.ring(own, start);
}

// ---- Fallout 4's clip names ----
struct Slot { string gait, stance, way; };
static bool eat(string& s, std::initializer_list<const char*> words, string& got, bool back = false)
{
    for (const char* w : words) { size_t n = strlen(w); if (back ? ends(s, w) : starts(s, w)) { got = w; s = back ? s.substr(0, s.size() - n) : s.substr(n); return true; } } return false;
}
static bool gun_slot(string s, Slot& o)
{
    string pre, gait, tail, stance; if (!eat(s, {"sneakwpn", "wpn"}, pre) || !eat(s, {"walk", "run"}, gait)) return false; eat(s, {"_back", "_forward"}, tail, true); if (!eat(s, {"ready", "relaxed"}, stance, true)) return false;
    size_t p = s.find("backpedal"); if (p != string::npos) s.replace(p, 9, "backward");
    const map<string, string> ways = {{"forward", "000"}, {"forwardright", "045"}, {"right", "090"}, {"backwardright", tail == "_forward" ? "140" : "130"}, {"backward", "180"}, {"backwardleft", "225"}, {"left", "270"}, {"forwardleft", tail == "_back" ? "320" : "310"}};
    auto w = ways.find(s); if (w == ways.end()) return false; o = {pre + gait, stance, w->second}; return true;
}
static bool move_slot(string s, Slot& o)
{
    string gait, tail; if (!eat(s, {"sneakrun", "sneakwalk", "run", "walk"}, gait)) return false; eat(s, {"relaxed", "forwardfacing"}, tail, true);
    const map<string, string> ways = {{"forward", "000"}, {"forwardright", "045"}, {"right", "090"}, {"backwardright", tail == "forwardfacing" ? "140" : "130"}, {"backward", "180"}, {"backwardleft", "225"}, {"left", "270"}, {"forwardleft", "310"}};
    auto w = ways.find(s); if (w == ways.end()) return false; o = {gait, tail == "relaxed" ? "relaxed" : "ready", w->second}; return true;
}
static vector<string> clips_in(const Game& g, const string& folder)
{
    vector<string> r; for (auto& n : g.names(folder)) { string s = n.substr(folder.size()); if (s.find('/') == string::npos && ends(s, ".hkx")) r.push_back(s.substr(0, s.size() - 4)); } return r;
}

// ---- the jobs ----
struct Guns { const char *old_folder, *new_folder, *own; };                      // where Fallout 4 keeps each set, where the player's copy goes, 76's folder (0: hips and legs only)
static const Guns kGuns[] = {{"weapon/pistol/player/", "weapon/pistol/player/", "weapon/pistol/"}, {"player/", "player/", ""}, {"weapon/gripriflestraight/player/", "weapon/gripriflestraight/player/", 0},
    {"weapon/gripheavy/", "weapon/gripheavy/player/", "weapon/gripheavy/"}, {"weapon/gripshoulderfired/", "weapon/gripshoulderfired/player/", "weapon/gripshoulderfired/"}};
static const pair<const char*, const char*> kGunGaits[] = {{"wpnrun", "ready"}, {"wpnwalk", "ready"}, {"wpnrun", "relaxed"}, {"wpnwalk", "relaxed"}, {"sneakwpnrun", "ready"}, {"sneakwpnwalk", "ready"}};
struct Set { bool armor; string folder; vector<string> from; bool legs_only, guns; };

static Result gun_job(const Build& B, const Guns& k, const string& gait, const string& stance)
{
    Result r; vector<string> folders; if (k.own) folders.push_back(kPeople + k.own); folders.push_back(kPeople); Ring c = ring(B.people, folders, gait, stance, {kPeople, kPeople + "weapon/pistol/"}, false, false);
    bool legs = !k.own || string(k.own) == "weapon/gripshoulderfired/" || pick(B.g7, {kPeople + k.own}, gait, stance, "000").empty(); string old = kPeople + k.old_folder;
    for (auto& name : clips_in(B.g4, kPeople + "player/")) {
        Slot s; if (!gun_slot(name, s) || s.gait != gait || s.stance != stance) continue; string q = old + (ends(old, "player/") ? "" : "player/") + name + ".hkx"; if (!B.g4.has(q)) q = old + name + ".hkx";
        Cycle x = B.people.cycle4(q); string to = kPeople + k.new_folder + name + ".hkx"; r.files[to] = B.people.fit(c.at(s.way), x, x.v, legs); if (q != to) r.moved[q] = to;
    }
    return r;
}
static Result set_job(const Build& B, const Set& k, const string& gait, const string& stance, const vector<pair<string, string>>& clips)
{
    Result r; const Body& b = k.armor ? B.armor : B.people; vector<string> folders; for (auto& f : k.from) folders.push_back(b.root + f); Ring c = ring(b, folders, gait, stance, folders, true, false); bool legs = k.legs_only || pick(B.g7, {folders[0]}, gait, stance, "000").empty();
    for (auto& n : clips) { string q = b.root + k.folder + n.first + ".hkx"; Cycle x = b.cycle4(q); if (x.speed() >= 5) r.files[q] = b.fit(c.at(n.second), x, x.v, legs); }
    return r;
}
static Result gait_job(const Build& B, const string& folder, const string& gait, const string& stance, const string& tag)
{
    Result r; Ring c = ring(B.people, {kNeutral + folder}, gait, stance, {}, true, true); Paces& p = r.paces["people " + folder + tag];
    for (auto& d : kDirections) { string k = d.name; double speed = tag == "Jog" ? (k == "180" || k == "225" ? 205 : 225) : tag == "SneakWalk" ? 48.136 * 1.8 : tag == "SneakRun" ? 222.319 : 0; Pace x; r.files[kNeutral + folder + "F76" + tag + k + ".hkx"] = B.people.loose(c.at(k), speed, x.v); x.speed = std::hypot(x.v[0], x.v[1]); p[k] = x; }
    return r;
}
static Result limp_job(const Build& B)
{
    const Body& b = B.people; Result r; Cycle f = b.cycle76(kLimp + "walkforward.hkx"); double at = f.left; f = shift(f, at); Cycle rt = shift(b.cycle76(kLimp + "walkright.hkx"), at), bk = shift(b.cycle76(kLimp + "walkbackward.hkx"), at), lf = shift(b.cycle76(kLimp + "walkleft.hkx"), at);
    Ring g = {{"000", f}, {"045", b.mix(f, rt, 45)}, {"090", rt}, {"140", b.mix(rt, bk, 135)}, {"130", b.mix(rt, bk, 140)}, {"180", bk}, {"225", b.mix(bk, lf, 225)}, {"270", lf}, {"320", b.mix(lf, f, 310)}, {"310", b.mix(lf, f, 315)}};
    for (auto& c : g) { Pace x; r.files[kLimp + "F76Walk" + c.first + ".hkx"] = b.loose(c.second, 0, x.v); x.speed = std::hypot(x.v[0], x.v[1]); r.paces["people Limp"][c.first] = x; }
    return r;
}
static Result jump_job(const Build& B, bool armor)                              // running jumps to the sides and back, with the events of the forward one
{
    Result r; const Body& b = armor ? B.armor : B.people; string folder = armor ? kArmor + "mt/" : kNeutral;
    for (string part : kParts) {
        string q = folder + "jumprun" + lower(part) + ".hkx"; Bytes base = B.g4.get(q), first = b.take(q, base, false, part == "Land").file; if (armor) r.files[q] = first;
        for (string side : kSides) r.files[folder + "F76JumpRun" + side + part + ".hkx"] = b.take(folder + "jumprun" + lower(side + part) + ".hkx", armor ? base : first, false, part == "Land").file;
    }
    return r;
}
static Result lean_job(const Build& B)                                          // still poses added on top of the movement; power armor doesn't lean, but needs clips by the same name
{
    Result r;
    for (auto& w : {pair<string, string>{"Left", "left"}, {"Right", "right"}, {"None", "forward"}}) {
        Clip c = B.people.clip76(kPeople + "wpnrelaxed_lean_" + w.second + "_additive.hkx"); Anim a(write_clip4(c)); Pose p(2, a.tracks); for (int f = 0; f < 2; ++f) for (int t = 0; t < a.tracks; ++t) { p.T(f, t) = a.pose.T(a.n - 1, t); p.Q(f, t) = a.pose.Q(a.n - 1, t); }
        r.files[kNeutral + "F76Lean" + w.first + ".hkx"] = store(c, p, {}); c.bone.clear(); int n = 0; for (int b : a.bone) { auto i = B.armor.ix.find(B.people.skel.names[b]); if (i != B.armor.ix.end()) { c.bone += raw((u16)i->second); ++n; } }
        Pose still(2, n); for (Quat& q : still.q) q = {0, 0, 0, 1}; r.files[kArmor + "mt/F76Lean" + w.first + ".hkx"] = store(c, still, {});
    }
    return r;
}
static Result armor_gait_job(const Build& B, const string& tag, const string& gait, const string& stance, const string& folder, const string& base, double scale)
{
    Result r; const Body& b = B.armor; Ring c = ring(b, {kArmor + folder}, gait, stance, {kArmor + folder}, true, false); Cycle x = b.cycle4(kArmor + base + ".hkx"); double front = c.at("000").speed();
    for (auto& d : kDirections) { const Cycle& k = c.at(d.name); double s = x.speed() * scale * (starts(tag, "Sneak") ? 1 : k.speed() / front); Pace p; p.v[0] = k.v[0] / k.speed() * s; p.v[1] = k.v[1] / k.speed() * s; p.speed = std::hypot(p.v[0], p.v[1]); r.files[kArmor + "mt/F76" + tag + d.name + ".hkx"] = b.fit(k, x, p.v, false); r.paces["armor " + tag][d.name] = p; }
    return r;
}

vector<Job> Build::jobs() const
{
    vector<Job> J; const Build& B = *this; vector<string> missing;
    for (auto& k : kGuns) for (auto& g : kGunGaits) J.push_back([&B, &k, &g] { return gun_job(B, k, g.first, g.second); });
    const vector<Set> sets = {{true, "grips/pistol/", {"grips/pistol/"}, false, true}, {true, "grips/rifle/", {"grips/rifle/"}, false, true}, {true, "grips/riflestraight/", {"grips/rifle/"}, true, true}, {true, "grips/minigun/", {"grips/minigun/"}, false, true},
        {true, "grips/shouldermounted/", {"grips/shouldermounted/"}, false, true}, {true, "1hm/", {"1hm/"}, false, false}, {true, "h2h/", {"h2h/"}, false, false}, {true, "mt/sneak/", {"mt/sneak/"}, false, false},
        {false, "1hm/", {"1hm/"}, false, false}, {false, "2hm/", {"2hm/", "2hmwide/"}, false, false}, {false, "2hmwide/", {"2hmwide/"}, false, false}, {false, "h2h/", {"h2h/"}, false, false}};
    for (auto& k : sets) {
        map<pair<string, string>, vector<pair<string, string>>> groups; for (auto& n : clips_in(g4, (k.armor ? kArmor : kPeople) + k.folder)) { Slot s; if (k.guns ? gun_slot(n, s) : move_slot(n, s)) groups[{s.gait, s.stance}].push_back({n, s.way}); }
        for (auto& g : groups) J.push_back([&B, k, g] { return set_job(B, k, g.first.first, g.first.second, g.second); });
    }
    for (string f : {"", "female/"}) { J.push_back([&B, f] { return gait_job(B, f, "walk", "relaxed", "Walk"); }); J.push_back([&B, f] { return gait_job(B, f, "run", "relaxed", "Run"); }); J.push_back([&B, f] { return gait_job(B, f, "run", "relaxed", "Jog"); }); }
    J.push_back([&B] { return gait_job(B, "", "sneakwalk", "ready", "SneakWalk"); }); J.push_back([&B] { return gait_job(B, "", "sneakrun", "ready", "SneakRun"); });
    J.push_back([&B] { return armor_gait_job(B, "Walk", "walk", "relaxed", "mt/", "mt/walkforward", 1); }); J.push_back([&B] { return armor_gait_job(B, "Jog", "run", "relaxed", "mt/", "mt/jogforward", 1); });
    J.push_back([&B] { return armor_gait_job(B, "Run", "run", "relaxed", "mt/", "mt/runforward", 1); }); J.push_back([&B] { return armor_gait_job(B, "SneakWalk", "sneakwalk", "ready", "mt/sneak/", "mt/sneak/sneakwalkforward", 1.8); });
    J.push_back([&B] { return armor_gait_job(B, "SneakRun", "sneakrun", "ready", "mt/sneak/", "mt/sneak/sneakrunforward", 1); });
    J.push_back([&B] { return limp_job(B); }); J.push_back([&B] { return jump_job(B, false); }); J.push_back([&B] { return jump_job(B, true); }); J.push_back([&B] { return lean_job(B); });
    auto take = [&](const Body& b, const char* const* list, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            string to = list[i], from = to; size_t p = to.find(" < "); if (p != string::npos) { from = to.substr(p + 3); to = to.substr(0, p); } string q = b.root + to + ".hkx", s = b.root + from + ".hkx"; if (!g4.has(q)) missing.push_back("Fallout 4: " + q); if (!g7.has(s)) missing.push_back("Fallout 76: " + s);
            J.push_back([&b, q, s, to] { Taken t = b.take(s, b.g4.get(q), has(q, "sprint") || has(q, "run"), has(to, "jumprun") && ends(to, "land")); Result r; r.travel[q.substr(7, q.size() - 11)] = travel_entry(t); r.files[q] = t.file; return r; });
        }
    };
    take(people, kTakePeople, sizeof kTakePeople / sizeof *kTakePeople); take(people_first, kTakePeopleFirst, sizeof kTakePeopleFirst / sizeof *kTakePeopleFirst); take(armor, kTakeArmor, sizeof kTakeArmor / sizeof *kTakeArmor); take(armor_first, kTakeArmorFirst, sizeof kTakeArmorFirst / sizeof *kTakeArmorFirst);
    if (!missing.empty()) throw Problem("Some animations this needs aren't there (" + std::to_string(missing.size()) + "), for example:\n  " + missing[0] + "\nLet Steam verify both games' files. If it still happens, a game update moved them and this converter needs an update.");
    return J;
}

// ---- tying it together ----
struct Lines { vector<string> l; string end; };
static Lines lines(const Bytes& d)
{
    Lines r; r.end = has(d, "\r\n") ? "\r\n" : "\n"; string s; for (char c : d) if (c == '\n') { r.l.push_back(s); s.clear(); } else if (c != '\r') s += c; r.l.push_back(s); return r;
}
static Bytes join(const vector<string>& l, const string& end) { Bytes o; for (size_t i = 0; i < l.size(); ++i) o += (i ? end : "") + l[i]; return o; }

map<string, Bytes> Build::assemble(vector<Result>& results, const vector<string>& other) const
{
    map<string, Bytes> out, travel; map<string, string> moved; map<string, Paces> paces; auto graphs = read_graphs(g4.folder);
    for (bool whole : {true, false}) for (auto& r : results) if (r.travel.empty() != whole) for (auto& f : r.files) out[lower(f.first)] = std::move(f.second);        // a whole clip gives way to a movement clip of the same name
    for (auto& r : results) { travel.insert(r.travel.begin(), r.travel.end()); moved.insert(r.moved.begin(), r.moved.end()); paces.insert(r.paces.begin(), r.paces.end()); }
    for (auto& f : build_graphs(g4)) out[f.first] = f.second;

    // holstered movement: clip lists for everyone who uses the graph, speeds for the player
    vector<string> names; for (string t : kGaits) for (auto& d : kDirections) names.push_back("F76" + t + d.name); for (string s : kSides) for (string p : kParts) names.push_back("F76JumpRun" + s + p); for (const char* s : {"Left", "Right", "None"}) names.push_back(string("F76Lean") + s);
    for (u32 race : {kHuman, kPowerArmor}) for (auto& g : graphs[race]) {
        if (!ends(g.behavior, "MTBehavior.hkx")) continue; string file = kLists + "animationfiledata/" + g.id + ".txt", speed = kLists + "animationspeedinfo/" + g.id + ".txt"; Lines l = lines(g4.get(file)); vector<string> x(l.l.begin(), l.l.begin() + 3), clips; for (size_t i = 4; i < l.l.size(); ++i) if (!l.l[i].empty()) clips.push_back(l.l[i]); need((int)clips.size() == std::stoi(l.l.at(3)), "a clip list of a new kind");
        for (auto& n : names) { string found; for (auto& p : g.paths) if (out.count(in_meshes(p) + "/" + lower(n) + ".hkx")) { found = p + "\\" + n + ".hkx"; break; } need(!found.empty(), "a graph that can't reach the new clips"); clips.push_back(found); }
        x.push_back(std::to_string(clips.size())); x.insert(x.end(), clips.begin(), clips.end()); out[file] = join(x, l.end) + l.end;
        if (race == kPowerArmor) out[speed] = speed_list(g4.get(speed), paces.at("armor Walk"), paces.at("armor Jog"), paces.at("armor Run"));
        else if (g.flavor("AnimArchetypePlayer")) { string f = g.flavor("Female") ? "female/" : ""; out[speed] = speed_list(g4.get(speed), paces.at(g.flavors.size() == 3 ? "people Limp" : "people " + f + "Walk"), paces.at("people " + f + "Jog"), paces.at("people " + f + "Run")); }
    }

    // heavy and shoulder guns: Fallout 4 shares these clips with everyone, so the player's lists point at a folder of its own
    set<string> ours, shared; for (auto& g : graphs[kHuman]) (g.flavor("AnimArchetypePlayer") ? ours : shared).insert(kLists + "animationfiledata/" + g.id + ".txt"); for (auto& s : shared) ours.erase(s);
    for (auto& m : moved) need(out.count(m.second) != 0, "a player clip that wasn't made");
    for (auto& n : other) if (has(n, "/animationfiledata/") && has(lower(g4.get(n)), "\\player\\")) ours.insert(n);
    for (auto& n : ours) {
        Lines l = lines(g4.get(n)); bool hit = false; for (size_t i = 4; i < l.l.size(); ++i) if (moved.count(in_meshes(l.l[i]))) { string y = swap_slashes(l.l[i], '/', '\\'); size_t j = y.rfind('\\'); l.l[i] = l.l[i].substr(0, j) + "\\Player" + y.substr(j); hit = true; }
        if (hit) out[n] = join(l.l, l.end);
    }

    // how far each replaced clip travels, and when its events fire
    set<string> seen; auto numbered = [](const string& n) { size_t s = n.rfind('/') + 1; return ends(n, ".txt") && n.size() > s + 4 && std::all_of(n.begin() + s, n.end() - 4, [](char c) { return c >= '0' && c <= '9'; }); };
    for (auto& n : g4.names(kLists + "animationoffsets/")) if (numbered(n)) { seen.insert(n); Bytes x = replace_travel(g4.get(n), 0, travel); if (!x.empty()) out[n] = x; }
    Bytes single = g4.get(kLists + "behaviorclipinformationandsubgraphanimationoffsetssinglefile.txt");
    for (auto& s : packed_travel_lists(single)) { string n = kLists + "animationoffsets/" + s.first + ".txt"; if (seen.count(n)) continue; Bytes x = replace_travel(single, s.second, travel); if (!x.empty()) out[n] = x; }
    return out;
}
vector<string> check(const map<string, Bytes>& files)
{
    vector<string> bad;
    for (auto& f : files) {
        if (ends(f.first, ".hkx") && !has(f.first, "/behaviors/")) { try { Anim a(f.second); for (auto& t : a.pose.t) for (double x : t) need(std::isfinite(x), "number"); for (auto& q : a.pose.q) for (double x : q) need(std::isfinite(x), "number"); } catch (const std::exception&) { bad.push_back(f.first); } }
        else if (has(f.first, "/animationfiledata/")) for (auto& y : lines(f.second).l) if (has(y, "\\F76") && ends(lower(y), ".hkx") && !files.count(in_meshes(y))) bad.push_back(f.first + " > " + y);
    }
    return bad;
}
