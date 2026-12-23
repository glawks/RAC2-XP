// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where Going Commando keeps what the mod reads and writes, on each disc. The addresses and record
// layouts are rac2-decomp's and openrac-mods' NG++'s (GPL-3.0-or-later); every address goes through
// the port's relocate, because a level moves its globals.
#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

#include "openrac/mod.hpp"
#include "rules.h"

namespace rac2xp {

struct Disc {
    const char* version;
    std::uint32_t weapon_table;  // The items' versions, kRowBytes each.
    std::uint32_t slot;          // u8 per item: its version's row.
    std::uint32_t xp;            // s32 per item, in 32nds of a point.
    std::uint32_t hero;
    std::uint32_t nanotech_xp;   // s32: every kill's XP is added here too.
    std::uint32_t moby_table;    // u32 first moby; +8 past the last.
};

inline constexpr Disc kDiscs[] = {
    {"ntsc", 0x239BA0u, 0x139568u, 0x139868u, 0x189E20u, 0x1A7A0Cu, 0x1B1B5Cu},
    {"pal", 0x239BA0u, 0x1395E8u, 0x1398E8u, 0x189EA0u, 0x1A7A94u, 0x1B1B5Cu},
    {"ntsc2", 0x239B20u, 0x139568u, 0x139868u, 0x189E20u, 0x1A7A14u, 0x1B1ADCu},
};

inline const Disc* disc_of(std::string_view version) {
    for (const Disc& disc : kDiscs) {
        if (version == disc.version) return &disc;
    }
    return nullptr;
}

// Items named in the code.
inline constexpr int kSheepinator = 16;
inline constexpr int kZodiac = 43;
inline constexpr int kWalloper = 53;
// The unused id glawks' Custom Weapon Framework puts its weapons in hand as.
inline constexpr int kCustomWeapon = 33;

// Shots and blasts that belong to one weapon whatever is in hand when they land, by moby class:
// the game's own list (moby_get_kind_slot, func_002AD980) and the classes NG++ found.
struct ShotClass {
    int moby_class;
    int item;
};
inline constexpr ShotClass kShotClasses[] = {
    {2662, 41}, {2690, 41}, {3079, 42}, {3300, 42}, {3301, 42}, {3070, 42}, {2170, 22}, {3329, 24},
    {1486, 24}, {1497, 24}, {2862, 29}, {1481, 29}, {4406, 29}, {3684, 37}, {3790, 37}, {1498, 27},
    {2473, 28}, {2715, 28}, {2904, 32}, {3705, 32}, {3755, 32}, {121, 12},  {172, 14},  {1490, 30},
    {3077, 30}, {1489, 26}, {2801, 26}, {3799, 44}, {2652, 45}, {4498, 45}, {177, 18},  {1494, 23},
    {3800, 9},
};

// Reads and writes of the game's records. Holds no state of its own.
class Game {
public:
    using Relocate = std::function<std::uint32_t(std::uint32_t)>;
    Game(openrac::Memory memory, const Disc& disc, Relocate relocate)
        : m_memory(memory), m_disc(disc), m_relocate(std::move(relocate)) {}

    template <class T>
    T read(std::uint32_t at) const { return m_memory.read<T>(at); }

    // Whether [at, at + size) is game memory: main RAM or the port's own region.
    static bool valid(std::uint32_t at, std::uint32_t size) {
        return (at != 0 && at <= 0x02000000u - size)
               || (at >= 0xE0000000u && at <= 0xE1000000u - size);
    }

    // ---- Mobys ----
    int moby_class(std::uint32_t moby) const { return read<std::uint16_t>(moby + 0xAAu); }
    int uid(std::uint32_t moby) const { return read<std::int16_t>(moby + 0xB2u); }
    int kill_xp(std::uint32_t moby) const { return read<std::int16_t>(moby + 0xB6u); }
    bool live(std::uint32_t moby) const { return read<std::uint8_t>(moby + 0x20u) < 0x80u; }

    // The class record's kind 5: what the game counts as an enemy.
    bool enemy(std::uint32_t moby) const {
        if (!valid(moby, 0x100u)) return false;
        const auto info = read<std::uint32_t>(moby + 0x24u);
        return valid(info, 0x48u) && read<std::int16_t>(info + 0x46u) == 5;
    }

    // The moby's health record, 0 for none: f32 health, +4 s16 full health, +0x17 u8 the item of
    // its last hit (255 none), which the game gives the kill's XP to.
    std::uint32_t health_record(std::uint32_t moby) const {
        if (!valid(moby, 0x100u) || (read<std::uint16_t>(moby + 0x34u) & 0x20u) == 0) return 0;
        const auto vars = read<std::uint32_t>(moby + 0x68u);
        if (!valid(vars, 4u)) return 0;
        const auto record = read<std::uint32_t>(vars);
        return valid(record, 0x20u) ? record : 0;
    }

    template <class F>
    void each_moby(F&& visit) const {
        const auto table = m_relocate(m_disc.moby_table);
        const auto first = read<std::uint32_t>(table), end = read<std::uint32_t>(table + 8u);
        if (end <= first || (end - first) / 0x100u > 8192u || !valid(first, end - first)) return;
        for (auto moby = first; moby + 0x100u <= end; moby += 0x100u) {
            if (live(moby)) visit(moby);
        }
    }

    // ---- Items ----
    std::int32_t xp(int item) const { return read<std::int32_t>(xp_at(item)); }
    void add_xp(int item, std::int32_t amount) const {
        m_memory.write(xp_at(item), xp(item) + amount);
    }
    std::int32_t nanotech_xp() const {
        return read<std::int32_t>(m_relocate(m_disc.nanotech_xp));
    }
    // Whether the item has versions to level through (the wrench and the gadgets have none).
    bool levels(int item) const {
        const auto at = row(item);
        return item == kCustomWeapon || read<std::int16_t>(at + 0x4Au) != 0
               || read<std::int16_t>(at + 0x4Cu) != 0;
    }
    int held() const {
        return read<std::int32_t>(m_relocate(m_disc.hero) + 0x1248u);
    }

    // The item a hit from the moby `source` counts for, kOther for none. `shot_item` is the weapon
    // the port saw fire that moby, -1 when it saw none.
    int item_of(std::uint32_t source, int shot_item) const;

private:
    std::uint32_t xp_at(int item) const {
        return m_relocate(m_disc.xp) + 4u * static_cast<std::uint32_t>(item);
    }
    std::uint32_t row(int item) const {
        const auto index =
            read<std::uint8_t>(m_relocate(m_disc.slot) + static_cast<std::uint32_t>(item));
        return m_relocate(m_disc.weapon_table) + 0xE0u * index;
    }

    openrac::Memory m_memory;
    const Disc& m_disc;
    Relocate m_relocate;
};

}  // namespace rac2xp
