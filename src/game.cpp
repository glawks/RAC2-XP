// SPDX-License-Identifier: GPL-3.0-or-later
#include "game.h"

namespace rac2xp {

int Game::item_of(std::uint32_t source, int shot_item) const {
    // Fired before a weapon switch: still the weapon that fired it.
    if (shot_item >= 0 && shot_item < kItems) return shot_item;
    if (!valid(source, 0x100u)) return kOther;

    const int source_class = moby_class(source);
    for (const ShotClass& shot : kShotClasses) {
        if (shot.moby_class == source_class) return shot.item;
    }

    const auto hero = m_relocate(m_disc.hero);
    const auto hero_moby = read<std::uint32_t>(hero + 0x2290u);
    const auto held_moby = read<std::uint32_t>(hero + 0x1220u);
    const auto owner = read<std::uint32_t>(source + 0xB8u);
    const int hand = held();
    const int hand_item = hand >= 0 && hand < kItems ? hand : kOther;

    // The hero, or what is in his hand (the wrench too), or something that made.
    if (source == hero_moby || (held_moby != 0 && (source == held_moby || owner == held_moby))) {
        return hand_item;
    }

    // As the game does: the item whose current version is of the source's or its owner's class.
    const int owner_class = valid(owner, 0x100u) ? moby_class(owner) : 0;
    for (int item = 0; item < kItems; ++item) {
        const auto row_class = read<std::int32_t>(row(item) + 0x14u);
        if (row_class > 0 && (row_class == source_class || row_class == owner_class)) return item;
    }

    if (owner != 0 && owner == hero_moby) return hand_item;
    // The Walloper's punches come from a moby no version names.
    return hand == kWalloper && !enemy(source) ? kWalloper : kOther;
}

}  // namespace rac2xp
