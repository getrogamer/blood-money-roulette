#pragma once

#include <array>
#include <cstdint>
#include <string>
#include "names.hpp"

namespace RouletteActorIdentity {
using Address = std::uintptr_t;

struct Identity {
    // The first meaningful geometry name above Ground, suitable for Names::Target.
    std::string rawName;
    // Full geometry ancestry for diagnostics. Never used as a uniqueness key.
    std::string ancestry;
    // Native ZREF, including its allocator generation. Zero means unavailable.
    std::uint32_t reference = 0;
    // Unique within a mission, even when every geometry node is called Ground.
    std::string key;
};

inline bool GenericNode(const std::string& raw) {
    const auto leaf = RouletteNames::Lower(RouletteNames::Leaf(raw));
    return leaf.empty() || leaf == "ground" || leaf == "actor" || leaf == "geom" ||
           leaf == "root" || leaf == "characters" || leaf == "actors" ||
           leaf == "specials" || leaf == "special_characters" || leaf == "group";
}

// Callbacks must perform guarded reads and return zero/empty on unreadable memory.
// actor+4 -> ZBaseGeom; geom+0x50 -> parent geometry; geom+0x6C -> name.
// The actor's own geometry is normally named Ground. Its parent carries the
// character name (e.g. Characters!Special_characters!DonChileanSon).
template<class Read32, class ReadText>
inline std::string Name(Address actor, Read32 read32, ReadText text,
                        std::string* ancestry = nullptr) {
    Address geom = actor >= 0x10000 ? static_cast<Address>(read32(actor + 4)) : 0;
    std::array<Address, 16> visited{};
    std::string firstMeaningful;
    if (ancestry) ancestry->clear();
    for (std::size_t depth = 0; depth < visited.size() && geom >= 0x10000; ++depth) {
        for (std::size_t i = 0; i < depth; ++i) if (visited[i] == geom) return firstMeaningful;
        visited[depth] = geom;
        const std::string raw = text(static_cast<Address>(read32(geom + 0x6C)));
        if (ancestry && !raw.empty()) {
            if (!ancestry->empty()) *ancestry += " <- ";
            *ancestry += raw;
        }
        if (firstMeaningful.empty() && !GenericNode(raw)) firstMeaningful = raw;
        geom = static_cast<Address>(read32(geom + 0x50));
    }
    return firstMeaningful;
}

// Read-only equivalent of native ZGEOM::GetRef. The caller supplies *engineDbGlobal,
// where engineDbGlobal is the absolute operand at validated RefToPtr signature+1.
// Verified in the unpacked Steam build: GetRef 0x4E50F0 -> 0x4628C0 -> 0x460F30.
// Do not use vtable GetObjectId: that returns a class ID shared by every actor.
template<class Read32, class Read16>
inline std::uint32_t Reference(Address actor, Address engineDatabase,
                               Read32 read32, Read16 read16) {
    if (actor < 0x10000 || engineDatabase < 0x10000) return 0;
    const Address geom = static_cast<Address>(read32(actor + 4));
    const Address allocator = static_cast<Address>(read32(engineDatabase + 0x0C));
    if (geom < 0x10000 || allocator < 0x10000) return 0;
    const std::uint32_t stride = read32(allocator + 4);
    const std::uint32_t capacity = read32(allocator + 8);
    const Address begin = static_cast<Address>(read32(allocator + 0x0C));
    const Address generations = static_cast<Address>(read32(allocator + 0x10));
    // Bounded checks prevent division errors and malformed allocator arithmetic.
    if (stride < 0x70 || stride > 0x1000 || capacity == 0 || capacity > 0x100000 ||
        begin < 0x10000 || generations < 0x10000 || geom < begin) return 0;
    const std::uint64_t displacement = static_cast<std::uint64_t>(geom - begin);
    if (displacement % stride || displacement / stride >= capacity) return 0;
    const std::uint32_t index = static_cast<std::uint32_t>(displacement / stride);
    const auto generation = static_cast<std::int16_t>(read16(generations + index * 2u));
    if (generation < 0) return 0;
    // RefToPtr returns geom+0x60. Validate the reverse link before accepting a ref.
    if (static_cast<Address>(read32(geom + 0x60)) != actor) return 0;
    const std::uint64_t reference = static_cast<std::uint64_t>(generation) * capacity + index + 1u;
    if (!reference || reference >= 0x40000000u) return 0;
    return static_cast<std::uint32_t>(reference);
}

template<class Read32, class Read16, class ReadText>
inline Identity Inspect(Address actor, Address engineDatabase, unsigned actorIndex,
                        Read32 read32, Read16 read16, ReadText text) {
    Identity result;
    result.rawName = Name(actor, read32, text, &result.ancestry);
    result.reference = Reference(actor, engineDatabase, read32, read16);
    result.key = result.reference ? "ref:" + std::to_string(result.reference)
                                 : "actor-index:" + std::to_string(actorIndex);
    return result;
}
}
