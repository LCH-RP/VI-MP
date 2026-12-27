// Lab only, on this fork: what the game keeps around the head of a ped, copied out to be read offline. Read only.
// To learn where people with the same head mesh differ. A record is u64 address, u32 length, then the bytes.
// Included by vimp.cpp inside its namespace, after pedhead.h.
#pragma once

namespace headdump {

constexpr size_t kMost = 1200 * 1024;

struct Out {
    std::string bytes;
    std::unordered_set<uint64_t> seen;
    // Copies n bytes at `at`, or what of them can be read; the words that came in.
    std::vector<uint64_t> add(uint64_t at, size_t n) {
        std::vector<uint64_t> w;
        if (!headmesh::pointer(at) || bytes.size() + n + 12 > kMost || !seen.insert(at).second) return w;
        w.resize(n / 8);
        if (!pedhead::g_memory.read(at, w.data(), n)) {
            n = std::min(n, static_cast<size_t>(0x1000 - (at & 0xFFF))) & ~size_t(7);
            w.resize(n / 8);
            if (!n || !pedhead::g_memory.read(at, w.data(), n)) return {};
        }
        const uint32_t len = static_cast<uint32_t>(n);
        bytes.append(reinterpret_cast<const char*>(&at), 8);
        bytes.append(reinterpret_cast<const char*>(&len), 4);
        bytes.append(reinterpret_cast<const char*>(w.data()), n);
        return w;
    }
};

std::string base64(const std::string& in) {
    static constexpr char kSet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(in.size() * 4 / 3 + 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        uint32_t v = 0;
        for (size_t k = 0; k < 3; ++k) v = v << 8 | (i + k < in.size() ? static_cast<uint8_t>(in[i + k]) : 0u);
        for (size_t k = 0; k < 4; ++k) out += k <= in.size() - i ? kSet[v >> (18 - 6 * k) & 63] : '=';
    }
    return out;
}

// Null and the records in base64, or why not.
const char* take(Entity e, std::string& text) {
    headmesh::Result r;
    const char* why = pedhead::find(e, r);
    if (why) return why;
    const uint64_t ped = resolveEntity(&e);
    Out out;
    uint64_t draw = 0, look = 0, list = 0;
    auto& mem = pedhead::g_memory;
    if (!mem.read(ped + 0x28, &draw, 8) || !mem.read(draw + 0x150, &look, 8) || !mem.read(look + 0x30, &list, 8)) return "not ready";
    const auto isInside = [&](uint64_t v) { uint64_t lo = 0, hi = 0; return headmesh::pointer(v) && mem.known(v, lo, hi); };
    const headmesh::Mesh& head = r.meshes[static_cast<size_t>(r.best)];
    // The ped's place in the list, then its models with what they name, and what that names.
    const auto piece = out.add(list + size_t(head.piece) * 0x50, 0x50);
    for (size_t d = 0; d + 1 < piece.size() && d < 9; d += 3) {
        if (!isInside(piece[d])) continue;
        for (const uint64_t a : out.add(piece[d], 0x400)) {
            if (!isInside(a)) continue;
            for (const uint64_t b : out.add(a, 0x400))
                if (isInside(b)) out.add(b, 0x80);
        }
    }
    // What belongs to this person alone. The piece's own objects, one for each detail, with two steps of what they name.
    for (size_t d = 1; d < piece.size() && d < 9; d += 3) {
        for (const uint64_t a : out.add(piece[d], 0x200)) {
            if (!headmesh::pointer(a) || isInside(a)) continue;
            for (const uint64_t b : out.add(a, 0x200))
                if (headmesh::pointer(b) && !isInside(b)) out.add(b, 0x100);
        }
    }
    // The look and what it names: lists with a row or more for each piece.
    for (const uint64_t a : out.add(look, 0x400))
        if (headmesh::pointer(a) && !isInside(a)) out.add(a, 0x2000);
    // Every store of controls of its rig: the body's is one of them.
    uint32_t id = 0;
    uintptr_t object = 0, inner = 0, controls = 0;
    if (mem.read(ped + 0x9C, &id, 4) && pedbody::GameBody(e, static_cast<uintptr_t>(ped), id).chain(object, inner, controls)) {
        out.add(object, 0x200);
        out.add(inner, 0x200);
        const auto stores = out.add(controls, 0x100);
        for (size_t i = 2; i < 2 + pedbody::kTypes && i < stores.size(); ++i) {
            const uint64_t store = stores[i];
            uint64_t rows = 0, values = 0;
            uint32_t n = 0;
            if (!headmesh::pointer(store)) continue;
            out.add(store, 0x80);
            if (!mem.read(store + 0x20, &rows, 8) || !mem.read(store + 0x50, &n, 4) || !mem.read(store + 0x68, &values, 8) || !n || n > 8000) continue;
            // The list is aligned to 4 only; a value's place can be a little past n.
            out.add(rows & ~uint64_t(7), (size_t(n) * 12 + 15) & ~size_t(7));
            out.add(values & ~uint64_t(7), (size_t(n) * 4 + 0x107) & ~size_t(7));
        }
    }
    logf("head dump: %zu bytes, %zu objects", out.bytes.size(), out.seen.size());
    text = base64(out.bytes);
    return nullptr;
}

}  // namespace headdump
