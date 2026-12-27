// Small shared pieces: bytes in and out, errors a player can act on, compression.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::string;                      // raw file contents
using std::map; using std::pair; using std::set; using std::string; using std::vector;
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

struct Problem : std::runtime_error { using std::runtime_error::runtime_error; };      // something the player can act on

inline void need(bool ok, const char* what) { if (!ok) throw std::logic_error(what); }

template <class T> T get(const Bytes& d, size_t p)
{
    if (p + sizeof(T) > d.size() || p + sizeof(T) < p) throw std::out_of_range("read past the end of a file");
    T v; memcpy(&v, d.data() + p, sizeof v); return v;
}
template <class T> void set_at(Bytes& d, size_t p, T v)
{
    if (p + sizeof(T) > d.size()) throw std::out_of_range("write past the end of a file");
    memcpy(&d[p], &v, sizeof v);
}
template <class T> Bytes raw(T v) { return Bytes((const char*)&v, sizeof v); }
inline Bytes cut(const Bytes& d, size_t from, size_t to)
{
    if (from > to || to > d.size()) throw std::out_of_range("cut past the end of a file");
    return d.substr(from, to - from);
}
inline Bytes zeros(size_t n) { return Bytes(n, '\0'); }
inline Bytes pad_to(Bytes d, size_t n, char with = '\0') { d.append((n - d.size() % n) % n, with); return d; }
inline string text_at(const Bytes& d, size_t p) { size_t e = d.find('\0', p); if (e == Bytes::npos) throw std::out_of_range("text without an end"); return d.substr(p, e - p); }
inline string lower(string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
inline string swap_slashes(string s, char from, char to) { std::replace(s.begin(), s.end(), from, to); return s; }
inline bool starts(const string& s, const string& w) { return s.compare(0, w.size(), w) == 0; }
inline bool ends(const string& s, const string& w) { return s.size() >= w.size() && s.compare(s.size() - w.size(), w.size(), w) == 0; }
inline bool has(const string& s, const string& w) { return s.find(w) != string::npos; }
inline string upto(int n) { return std::to_string(n); }

Bytes unpack(const Bytes& packed, size_t size);
Bytes pack(const Bytes& data);
