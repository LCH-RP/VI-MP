// headmesh_test: the head's mesh found from a ped and measured (headmesh.h) in a made-up memory, no game.
#include <cstdio>
#include <map>

#include "headmesh.h"

using namespace headmesh;

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}
bool is(const char* got, const char* want) { return got && want ? !std::strcmp(got, want) : got == want; }

constexpr uint64_t kLo = 0x2F00000000ull, kHi = 0x3500000000ull;

struct Fake : Memory {
    std::map<uint64_t, std::vector<uint8_t>> blocks;
    size_t reads = 0;
    std::vector<uint8_t>& make(uint64_t at, size_t n) { return blocks[at] = std::vector<uint8_t>(n); }
    template <typename T> void put(uint64_t at, T v) {
        auto b = std::prev(blocks.upper_bound(at));
        std::memcpy(b->second.data() + (at - b->first), &v, sizeof v);
    }
    bool read(uint64_t at, void* out, size_t n) override {
        ++reads;
        auto b = blocks.upper_bound(at);
        if (b == blocks.begin()) return false;
        --b;
        if (at - b->first + n > b->second.size()) return false;
        std::memcpy(out, b->second.data() + (at - b->first), n);
        return true;
    }
    bool resources(uint64_t at, uint64_t& lo, uint64_t& hi) override {
        if (at < kLo || at >= kHi) return false;
        lo = kLo, hi = kHi;
        return true;
    }
};

struct Point {
    float x, y, z;
};
// A face's middle line on a head-sized shell: nose at 0.55, chin 0.09 below it, a dip 0.035 above. `flat`: no face.
std::vector<Point> head(bool flat = false, float aside = 0) {
    std::vector<Point> p;
    for (int i = 0; i <= 290; ++i) {
        const float z = 0.42f + 0.001f * static_cast<float>(i), up = z - 0.55f;
        float y = -0.09f;
        if (!flat) {
            if (up < -0.09f) y = 0.0f;                                         // the neck, far behind the chin
            else if (up <= 0.f) y = -0.10f - 0.02f * (1.f + up / 0.09f);       // chin to the tip of the nose
            else if (up < 0.035f) y = -0.12f + 0.03f * up / 0.035f;            // up the bridge
            else y = -0.09f - 0.01f * std::min(1.f, (up - 0.035f) / 0.03f);    // the forehead
        }
        for (float x : {-0.088f, 0.f, 0.088f}) p.push_back({x + aside, x == 0.f ? y : 0.f, z});
        p.push_back({aside, 0.09f, z});
    }
    return p;
}

// Writes a mesh the way the game packs it, in a mode's axis order.
void mesh(Fake& m, uint64_t at, const std::vector<Point>& points, uint32_t mode = 0) {
    static constexpr int kAxes[3][3] = {{2, 1, 0}, {2, 0, 1}, {0, 1, 2}};
    const size_t end = kHeader + points.size() * 8;
    m.make(at, end + 64);
    m.put<uint32_t>(at, kMark);
    m.put<uint32_t>(at + 4, static_cast<uint32_t>(end / 2) << 8 | 0x26);
    m.put<uint32_t>(at + 0x6C, mode);
    for (int s = 0; s < 3; ++s) {
        m.put<float>(at + 0x60 + s * 4, -0.5f);
        m.put<float>(at + 0x70 + s * 4, s == 2 ? 2.f / 65535.f : 2.f / 16777215.f);
    }
    for (size_t i = 0; i < points.size(); ++i) {
        const float v[3] = {points[i].x, points[i].y, points[i].z};
        uint64_t q[3];
        for (int s = 0; s < 3; ++s) q[s] = static_cast<uint64_t>(std::lround((v[kAxes[mode][s]] + 0.5) / (s == 2 ? 2.0 / 65535.0 : 2.0 / 16777215.0)));
        const uint64_t w = (q[0] >> 8) << 16 | (q[0] & 0xff) | (q[1] >> 8) << 32 | (q[1] & 0xff) << 8 | q[2] << 48;
        m.put(at + kHeader + i * 8, w);
    }
}

constexpr uint64_t kPed = 0x10000000, kDraw = 0x11000000, kLook = 0x12000000, kList = 0x13000000;
// A ped with this many pieces; model(i, d) is where the piece's model goes.
void ped(Fake& m, uint32_t pieces) {
    m.make(kPed, 0x400), m.make(kDraw, 0x400), m.make(kLook, 0x400), m.make(kList, size_t(pieces) * 0x50);
    m.put(kPed + 0x28, kDraw), m.put(kDraw + 0x150, kLook), m.put(kLook + 0x28, pieces), m.put(kLook + 0x30, kList);
}
// Model -> object -> mesh: two steps.
void model(Fake& m, int piece, int detail, uint64_t at, uint64_t vertices) {
    m.make(at, 0x400), m.make(at + 0x1000, 0x400);
    m.put(kList + size_t(piece) * 0x50 + size_t(detail) * 0x18, at);
    m.put(at + 0xB0, at + 0x1000);
    m.put(at + 0x1000 + 0x368, vertices);
}

void finds() {
    Fake m;
    ped(m, 3);
    mesh(m, kLo + 0x100000, head(true));  // a hat: a head's size, no face
    mesh(m, kLo + 0x200000, head());
    std::vector<Point> less;
    for (const Point& p : head())
        if (p.x > -0.05f) less.push_back(p);
    mesh(m, kLo + 0x300000, less);
    model(m, 0, 0, kLo + 0x1000000, kLo + 0x100000);
    model(m, 2, 2, kLo + 0x1010000, kLo + 0x200000);
    model(m, 2, 0, kLo + 0x1020000, kLo + 0x300000);
    Result r;
    check(is(find(m, kPed, r), nullptr) && r.pieces == 3 && r.meshes.size() == 3 && !r.cut, "every mesh of the ped, and a head among them");
    const Mesh& h = r.meshes[static_cast<size_t>(std::max(r.best, 0))];
    check(h.at == kLo + 0x200000 && h.piece == 2 && h.detail == 2 && h.steps == 2, "the head is the most detailed mesh with a face");
    check(h.head.vertices == head().size(), "its vertices are counted");
    check(std::fabs(h.face.noseZ - 0.55f) < 0.002f && std::fabs(h.face.chinZ - 0.46f) < 0.002f && std::fabs(h.face.eyeZ - 0.585f) < 0.004f, "the nose, the chin and the eye line are where they were put");
    const uint64_t shape = h.shape;
    Result again;
    find(m, kPed, again);
    check(again.meshes[static_cast<size_t>(again.best)].shape == shape, "the same shape twice");
    m.put<uint64_t>(kLo + 0x200000 + kHeader, 0x1234567812345678ull);
    find(m, kPed, again);
    check(again.best < 0 || again.meshes[static_cast<size_t>(again.best)].shape != shape, "one vertex moved: another shape");
}

void deeper() {
    Fake m;
    ped(m, 1);
    mesh(m, kLo + 0x200000, head());
    model(m, 0, 0, kLo + 0x1000000, kLo + 0x1002000);
    m.make(kLo + 0x1002000, 0x400);
    m.put(kLo + 0x1002000 + 0x10, kLo + 0x200000);
    Result r;
    check(is(find(m, kPed, r), nullptr) && r.meshes.size() == 1 && r.meshes[0].steps == 3, "a head one pointer further away is found too");
}

void modes() {
    for (uint32_t mode = 0; mode < 3; ++mode) {
        Fake m;
        ped(m, 1);
        mesh(m, kLo + 0x200000, head(false, 0.02f), mode);
        model(m, 0, 0, kLo + 0x1000000, kLo + 0x200000);
        Result r;
        char text[80];
        std::snprintf(text, sizeof text, "axis order %u: the same face, also when it is not centred", mode);
        check(is(find(m, kPed, r), nullptr) && std::fabs(r.meshes[0].box.lo[0] + 0.068f) < 0.001f && std::fabs(r.meshes[0].face.noseZ - 0.55f) < 0.002f, text);
    }
}

void refuses() {
    Result r;
    Fake m;
    check(is(find(m, kPed, r), "not ready") && is(find(m, 0, r), "not ready") && is(find(m, 0x10003, r), "not ready"), "no ped, no answer");
    ped(m, 65);
    check(is(find(m, kPed, r), "unexpected data"), "a count no ped has");
    ped(m, 0);
    check(is(find(m, kPed, r), "not ready"), "no pieces yet");
    ped(m, 2);
    m.put(kList, uint64_t(0x7000000));  // outside the resource memory
    check(is(find(m, kPed, r), "no mesh found") && r.objects == 0, "a model elsewhere is not followed");
    mesh(m, kLo + 0x100000, head(true));
    model(m, 0, 0, kLo + 0x1000000, kLo + 0x100000);
    check(is(find(m, kPed, r), "no head found") && r.meshes.size() == 1 && r.best == -1, "no face: said, with what was found");
    m.put<uint32_t>(kLo + 0x100000 + 4, 0xFFFFFFFFu);
    check(is(find(m, kPed, r), "no mesh found"), "a header with a length no mesh has");
    mesh(m, kLo + 0x100000, head());
    m.put<uint32_t>(kLo + 0x100000 + 0x6C, 9);
    check(is(find(m, kPed, r), "no mesh found"), "an axis order nobody knows");
    mesh(m, kLo + 0x100000, head());
    m.put<uint32_t>(kLo + 0x100000 + 0x60, 0x7FC00000u);
    check(is(find(m, kPed, r), "no mesh found"), "not a number");
    mesh(m, kLo + 0x100000, head());
    m.blocks[kLo + 0x100000].resize(kHeader + 100);
    check(is(find(m, kPed, r), "no mesh found"), "positions that cannot be read");
}

void bounded() {
    Fake m;
    ped(m, 64);
    // Objects that all name each other: without a bound and a memory of what was seen, no end.
    for (int i = 0; i < 400; ++i) m.make(kLo + 0x1000000 + size_t(i) * 0x1000, 0x400);
    for (int i = 0; i < 400; ++i)
        for (int k = 0; k < 128; ++k) m.put(kLo + 0x1000000 + size_t(i) * 0x1000 + size_t(k) * 8, kLo + 0x1000000 + size_t((i * 7 + k * 3) % 400) * 0x1000);
    for (int p = 0; p < 64; ++p)
        for (int d = 0; d < 3; ++d) m.put(kList + size_t(p) * 0x50 + size_t(d) * 0x18, kLo + 0x1000000 + size_t(p * 3 + d) * 0x1000);
    Result r;
    check(is(find(m, kPed, r), "no mesh found") && r.objects <= 400, "each object is read once");
    // More objects than the budget.
    for (int i = 0; i < 20000; ++i) m.make(kLo + 0x40000000 + size_t(i) * 0x1000, 0x400);
    for (int i = 0; i < 192; ++i)
        for (int k = 0; k < 128; ++k) m.put(kLo + 0x1000000 + size_t(i) * 0x1000 + size_t(k) * 8, kLo + 0x40000000 + size_t((i * 128 + k) % 20000) * 0x1000);
    check(is(find(m, kPed, r), "no mesh found") && r.cut && r.objects == kMaxObjects, "stops at the budget and says so");
}

}  // namespace

int main() {
    finds();
    deeper();
    modes();
    refuses();
    bounded();
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
