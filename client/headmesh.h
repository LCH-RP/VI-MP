// The mesh of the head a ped wears, found from the ped and measured (GetPedHeadMesh). Read only: nothing here writes.
// No game in here: memory is behind Memory (pedhead.h is the real one, headmesh_test.cpp has a made-up one).
//
// A ped's face is not on bones: the nose, the jaw and the lips are where the head's mesh puts them. So a face can only be
// given another shape in that mesh, and the first question is which mesh it is and whether a face can be told in it.
//
// Adapted from Modmee Character Editor (GPL-3.0-or-later, commit b503a12), source/src/facemesh.inc (fm_parse, fm_dec,
// fm_worn_head) and source/src/teeth_fit.inc (axes, decode, head_box, front_at, measure): the pieces a ped shows, the
// steps from a piece's model to its vertices, how a vertex is packed, and how a face is told from other meshes.
// Changed: written anew without state, every count and size has a bound, one budget for the whole search, every mesh
// found is reported and not only the head. Modmee saw the chain in the game on the story characters; that the head of
// other people is kept the same way is a guess there.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace headmesh {

constexpr uint32_t kMaxPieces = 64;
constexpr uint32_t kMinVertices = 100, kMaxVertices = 60000;
constexpr size_t kMaxMeshes = 192;
constexpr size_t kMaxObjects = 12000;  // objects read in one search
constexpr size_t kObject = 0x400;      // how much of an object is looked at
constexpr size_t kHeader = 0x80;       // the positions begin here
constexpr uint32_t kMark = 0x4042;
constexpr uint64_t kLeadLayout = 0x03d6c42600004042ull;  // the header's first 8 bytes on the story characters' heads

struct Memory {
    virtual ~Memory() = default;
    virtual bool read(uint64_t at, void* out, size_t n) = 0;  // all of it, or false
    // The game's resource memory `at` lies in, [lo, hi); false: it lies in none.
    virtual bool resources(uint64_t at, uint64_t& lo, uint64_t& hi) = 0;
};

struct Box {
    float lo[3] = {}, hi[3] = {};  // metres in the model: x to the side, y (the face looks to -y), z up
};
struct Header {
    uint32_t vertices = 0;
    uint32_t mode = 0;  // which axis each packed value holds
    float base[3] = {}, step[3] = {};
    uint64_t layout = 0;
};
// Points of a face on its middle line, in the model.
struct Face {
    bool ok = false;
    float noseY = 0, noseZ = 0;  // the tip of the nose
    float chinZ = 0;             // the lowest front point
    float eyeY = 0, eyeZ = 0;    // the dip between the nose and the forehead
};
struct Mesh {
    uint64_t at = 0;
    int piece = 0, detail = 0;  // place in the ped's list of pieces; 0 to 2, which of the piece's models
    int steps = 0;              // pointer steps from that model
    uint64_t shape = 0;         // a hash of the positions: the same head gives the same one in every session
    Header head;
    Box box;
    Face face;
};
struct Result {
    int pieces = 0;
    int best = -1;           // the head: an index into meshes
    size_t objects = 0;      // objects read by the last pass
    bool cut = false;        // stopped at a limit: there may be more
    std::vector<Mesh> meshes;
};

inline bool pointer(uint64_t v) { return v > 0x10000 && v < 0x7FFFFFFFFFFFull && !(v & 7); }

// A mesh's header: u32 mark, u32 stream table from +4 (an offset in units of two bytes above 8 other bits), +0x60 base, +0x6C
// mode, +0x70 step. The positions, 8 bytes each, run from +0x80 to the nearest other stream.
inline bool parse(const uint8_t (&b)[kHeader], Header& h) {
    uint32_t mark = 0, next = UINT32_MAX;
    std::memcpy(&mark, b, 4);
    if (mark != kMark) return false;
    for (int s = 1; s < 23; ++s) {
        uint32_t v = 0;
        std::memcpy(&v, b + s * 4, 4);
        const uint32_t off = (v >> 8) * 2;
        if (off > kHeader) next = std::min(next, off);
    }
    if (next == UINT32_MAX) return false;
    std::memcpy(&h.layout, b, 8);
    std::memcpy(h.base, b + 0x60, 12);
    std::memcpy(&h.mode, b + 0x6C, 4);
    std::memcpy(h.step, b + 0x70, 12);
    h.vertices = (next - static_cast<uint32_t>(kHeader)) / 8;
    for (int k = 0; k < 3; ++k)
        if (!std::isfinite(h.base[k]) || !std::isfinite(h.step[k]) || std::fabs(h.base[k]) > 100.f || std::fabs(h.step[k]) > 1.f) return false;
    return h.vertices >= kMinVertices && h.vertices <= kMaxVertices && h.mode <= 2;
}

// Three values in 64 bits: 24, 24 and 16 bits. Modes: 0 = z y x, 1 = z x y, 2 = x y z.
inline void decode(const Header& h, const std::vector<uint64_t>& words, std::vector<float>& xyz, Box& box) {
    static constexpr int kAxes[3][3] = {{2, 1, 0}, {2, 0, 1}, {0, 1, 2}};  // the axis of each packed value
    const int* axis = kAxes[h.mode];
    xyz.resize(words.size() * 3);
    for (int k = 0; k < 3; ++k) box.lo[k] = 1e9f, box.hi[k] = -1e9f;
    for (size_t i = 0; i < words.size(); ++i) {
        const uint64_t q = words[i];
        const uint32_t packed[3] = {static_cast<uint32_t>((((q >> 16) & 0xffff) << 8) | (q & 0xff)),
                                    static_cast<uint32_t>((((q >> 32) & 0xffff) << 8) | ((q >> 8) & 0xff)), static_cast<uint32_t>(q >> 48)};
        for (int s = 0; s < 3; ++s) {
            const float v = static_cast<float>(double(h.base[s]) + double(h.step[s]) * packed[s]);
            xyz[i * 3 + axis[s]] = v;
            box.lo[axis[s]] = std::min(box.lo[axis[s]], v);
            box.hi[axis[s]] = std::max(box.hi[axis[s]], v);
        }
    }
}

// A head with its neck; a story character's is 0.18 wide, 0.21 deep and 0.29 high.
inline bool headSized(const Box& b) {
    const float w = b.hi[0] - b.lo[0], d = b.hi[1] - b.lo[1], h = b.hi[2] - b.lo[2];
    return w > 0.11f && w < 0.32f && d > 0.12f && d < 0.40f && h > 0.15f && h < 0.55f;
}

// The foremost point of the middle line at a height.
inline bool frontAt(const std::vector<float>& p, float mid, float z, float behind, float& y) {
    float best = behind;
    for (size_t i = 0; i < p.size(); i += 3)
        if (std::fabs(p[i] - mid) < 0.006f && std::fabs(p[i + 2] - z) < 0.0025f) best = std::min(best, p[i + 1]);
    y = best;
    return best < behind;
}
// A face, or ok = false: hair, hats and other things of a head's size have no nose with a chin below and a dip above it.
inline Face measure(const std::vector<float>& p, const Box& box) {
    Face f;
    const float mid = 0.5f * (box.lo[0] + box.hi[0]);
    f.noseY = 1e9f;
    for (size_t i = 0; i < p.size(); i += 3)
        if (p[i + 1] < f.noseY) f.noseY = p[i + 1], f.noseZ = p[i + 2];
    f.chinZ = 1e9f;
    for (size_t i = 0; i < p.size(); i += 3)
        if (std::fabs(p[i] - mid) < 0.006f && p[i + 1] < f.noseY + 0.035f && p[i + 2] < f.noseZ) f.chinZ = std::min(f.chinZ, p[i + 2]);
    const float below = f.noseZ - f.chinZ;
    if (!(below > 0.05f && below < 0.13f)) return f;
    f.eyeY = -1e9f;
    int at = -1, n = 0;
    constexpr int kRows = 51;
    for (; n < kRows; ++n) {
        float y = 0;
        const float z = f.noseZ + 0.012f + 0.001f * static_cast<float>(n);
        if (frontAt(p, mid, z, f.noseY + 0.06f, y) && y > f.eyeY) f.eyeY = y, f.eyeZ = z, at = n;
    }
    f.ok = at > 0 && at < kRows - 1;  // the deepest row at either end: no dip
    return f;
}

// Reads one object; less when the next page cannot be read. How many whole pointers came in.
inline size_t object(Memory& m, uint64_t at, uint64_t (&out)[kObject / 8]) {
    if (m.read(at, out, kObject)) return kObject / 8;
    const size_t left = static_cast<size_t>(0x1000 - (at & 0xFFF));
    return left < kObject && left >= 8 && m.read(at, out, left) ? left / 8 : 0;
}

// Every mesh of the pieces `ped` (the game's object) shows, and which one is its head. Null, or why there is no answer.
// The chain: +0x28 what draws it, +0x150 of that its look, +0x28 of that the number of pieces and +0x30 their list; a
// piece is 0x50 bytes with up to three models, 0x18 apart. A model's vertices are one or two pointers away, all of them
// in the game's resource memory.
inline const char* find(Memory& m, uint64_t ped, Result& r) {
    r = {};
    uint64_t draw = 0, look = 0, list = 0;
    uint32_t count = 0;
    if (!pointer(ped) || !m.read(ped + 0x28, &draw, 8) || !pointer(draw) || !m.read(draw + 0x150, &look, 8) || !pointer(look) ||
        !m.read(look + 0x28, &count, 4) || !m.read(look + 0x30, &list, 8) || !count || !pointer(list))
        return "not ready";
    if (count > kMaxPieces) return "unexpected data";
    std::vector<uint64_t> pieces(size_t(count) * 10);
    if (!m.read(list, pieces.data(), pieces.size() * 8)) return "not ready";
    r.pieces = static_cast<int>(count);

    uint64_t lo = 0, hi = 0;
    std::unordered_set<uint64_t> seen;
    const auto inside = [&](uint64_t v) { return v >= lo && v < hi && !(v & 7); };
    const auto take = [&](uint64_t v, int piece, int detail, int steps) {  // true: a mesh, not an object to follow
        uint32_t mark = 0;
        if ((v & 0xF) || !m.read(v, &mark, 4) || mark != kMark) return false;
        Mesh x;
        uint8_t raw[kHeader];
        if (!m.read(v, raw, sizeof raw) || !parse(raw, x.head)) return false;
        if (!seen.insert(v).second) return true;
        if (r.meshes.size() >= kMaxMeshes) {
            r.cut = true;
            return true;
        }
        std::vector<uint64_t> words(x.head.vertices);
        if (!m.read(v + kHeader, words.data(), words.size() * 8)) return true;
        x.shape = 0xcbf29ce484222325ull;
        for (const uint64_t w : words) x.shape = (x.shape ^ w) * 0x100000001b3ull;
        std::vector<float> xyz;
        decode(x.head, words, xyz, x.box);
        if (headSized(x.box)) x.face = measure(xyz, x.box);
        x.at = v, x.piece = piece, x.detail = detail, x.steps = steps;
        r.meshes.push_back(x);
        return true;
    };
    const auto open = [&](uint64_t at, uint64_t (&out)[kObject / 8]) -> size_t {
        if (r.objects >= kMaxObjects) {
            r.cut = true;
            return 0;
        }
        if (!seen.insert(at).second) return 0;
        ++r.objects;
        return object(m, at, out);
    };
    // Two pointers from the model, as on the story characters; when that finds no head, a third one.
    const auto follow = [&](const auto& self, uint64_t at, int piece, int detail, int steps, int most) -> void {
        uint64_t in[kObject / 8];
        const size_t n = open(at, in);
        for (size_t i = 0; i < n; ++i)
            if (inside(in[i]) && !take(in[i], piece, detail, steps) && steps < most) self(self, in[i], piece, detail, steps + 1, most);
    };
    for (int most = 2; most <= 3 && r.best < 0; ++most) {
        seen.clear();
        for (const Mesh& x : r.meshes) seen.insert(x.at);
        r.objects = 0;
        for (uint32_t p = 0; p < count; ++p)
            for (int d = 0; d < 3; ++d) {
                const uint64_t model = pieces[size_t(p) * 10 + size_t(d) * 3];
                if (pointer(model) && (inside(model) || m.resources(model, lo, hi))) follow(follow, model, static_cast<int>(p), d, 1, most);
            }
        for (size_t i = 0; i < r.meshes.size(); ++i)
            if (r.meshes[i].face.ok && (r.best < 0 || r.meshes[i].head.vertices > r.meshes[size_t(r.best)].head.vertices)) r.best = static_cast<int>(i);
    }
    if (r.meshes.empty()) return "no mesh found";
    return r.best < 0 ? "no head found" : nullptr;
}

}  // namespace headmesh
