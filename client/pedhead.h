// The mesh of the head a ped wears, read from the game for headmesh.h (which says how it is found and measured).
// docs/ENGINE-ADDRESSES.md, "The mesh of a ped's head", has the offsets. Included by vimp.cpp inside its namespace, after
// pedbody.h; log lines start "head mesh:". Read only: nothing here writes to the game or calls into it but for the
// object of a script reference (resolveEntity).
#pragma once

namespace pedhead {

constexpr uint64_t kSmallestReserve = uint64_t(1) << 30;  // the game's resource memory is one reservation of gigabytes
constexpr uint64_t kPauseMs = 250;  // a search reads some thousand small objects: a script cannot ask every frame

class GameMemory final : public headmesh::Memory {
public:
    // The system copies and answers false where nothing can be read. A pointer in here may be a dead one, and an access
    // violation is dear under some game layers, which write down each one before our handler sees it.
    bool read(uint64_t at, void* out, size_t n) override {
        SIZE_T got = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), out, n, &got) && got == n;
    }
    bool resources(uint64_t at, uint64_t& lo, uint64_t& hi) override {
        if (at >= lo_ && at < hi_) {
            lo = lo_, hi = hi_;
            return true;
        }
        MEMORY_BASIC_INFORMATION mem{};
        if (!query(at, mem) || mem.State != MEM_COMMIT || !mem.AllocationBase) return false;
        const void* const owner = mem.AllocationBase;
        const uint64_t from = reinterpret_cast<uintptr_t>(owner);
        uint64_t to = from;
        for (int i = 0; i < 400000 && query(to, mem) && mem.AllocationBase == owner; ++i) to = reinterpret_cast<uintptr_t>(mem.BaseAddress) + mem.RegionSize;
        if (to - from < kSmallestReserve || at >= to) return false;
        lo = lo_ = from, hi = hi_ = to;
        return true;
    }

    // In the resource memory already found; asks nothing of the system.
    bool known(uint64_t at, uint64_t& lo, uint64_t& hi) const { return lo = lo_, hi = hi_, at >= lo_ && at < hi_; }

private:
    static bool query(uint64_t at, MEMORY_BASIC_INFORMATION& mem) {
        return VirtualQuery(reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), &mem, sizeof mem) == sizeof mem;
    }
    uint64_t lo_ = 0, hi_ = 0;
};

GameMemory g_memory;
uint64_t g_next = 0;

const char* find(Entity e, headmesh::Result& out) {
    if (!pedbody::supported()) return "unsupported";
    if (nowMs() < g_next) return "busy";
    const uintptr_t ped = e.valid() ? resolveEntity(&e) : 0;
    uint32_t id = 0;
    if (!plausiblePtr(ped) || !g_memory.read(ped + 0x9C, &id, sizeof id) || (id & 0x3E0000) != 0x60000) return "no ped";
    LARGE_INTEGER hz{}, t0{}, t1{};
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&t0);
    const char* why = headmesh::find(g_memory, ped, out);
    QueryPerformanceCounter(&t1);
    g_next = nowMs() + kPauseMs;
    logf("head mesh: %d pieces, %zu meshes, %zu objects read in %.1f ms%s: %s", out.pieces, out.meshes.size(), out.objects,
         1000.0 * double(t1.QuadPart - t0.QuadPart) / double(hz.QuadPart), out.cut ? " (stopped at a limit)" : "", why ? why : "head found");
    for (size_t i = 0; i < out.meshes.size(); ++i) {
        const headmesh::Mesh& m = out.meshes[i];
        if (static_cast<int>(i) != out.best && !headmesh::headSized(m.box)) continue;
        logf("head mesh: %s piece %d detail %d, %u vertices, mode %u, layout %016llx, shape %016llx, x %.3f..%.3f y %.3f..%.3f z %.3f..%.3f%s",
             static_cast<int>(i) == out.best ? "HEAD" : "also a head's size:", m.piece, m.detail, m.head.vertices, m.head.mode,
             static_cast<unsigned long long>(m.head.layout), static_cast<unsigned long long>(m.shape), m.box.lo[0], m.box.hi[0], m.box.lo[1],
             m.box.hi[1], m.box.lo[2], m.box.hi[2], m.face.ok ? ", a face" : "");
    }
    return why;
}

}  // namespace pedhead
