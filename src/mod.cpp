// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mod's entry point: settings, hooks and the shots the port reports.
#include <algorithm>
#include <memory>
#include <unordered_map>

#include "openrac/games/rac2.hpp"
#include "openrac/mod.hpp"
#include "tracker.h"

namespace {

using namespace rac2xp;

struct Shot {
    int item;
    int moby_class;
    std::uint32_t serial;
};

std::unique_ptr<Tracker> g_tracker;
std::unordered_map<int, Shot> g_shots;  // In flight, by moby slot.
bool g_trace = false;

Settings read_settings(const openrac::Mod& mod) {
    Settings s;
    s.share = mod.setting<bool>("share_by_damage");
    s.spread_rest = mod.setting<bool>("wrench_share_to_guns");
    s.scaling.strength = mod.setting<int>("health_scaling") / 100.0;
    s.scaling.least = mod.setting<double>("min_multiplier");
    s.scaling.most = mod.setting<double>("max_multiplier");
    g_trace = mod.setting<bool>("trace");
    return s;
}

// The weapon that fired `source`, when it is a shot still in flight; -1 otherwise.
int shot_item(const openrac::Mod& mod, std::uint32_t source) {
    if (g_shots.empty() || !Game::valid(source, 0x100u)) return -1;
    const auto it = g_shots.find(mod.moby_slot_of(source));
    // Another class: the shot is gone and its place reused.
    if (it == g_shots.end()
        || it->second.moby_class != mod.memory().read<std::uint16_t>(source + 0xAAu)) {
        return -1;
    }
    return it->second.item;
}

void load(openrac::Mod& mod) {
    const Disc* disc = mod.game() == "rac2" ? disc_of(mod.version()) : nullptr;
    if (disc == nullptr) throw openrac::Error("this mod is for Ratchet & Clank: Going Commando");

    g_shots.clear();
    g_tracker = std::make_unique<Tracker>(
        Game(mod.memory(), *disc, [&mod](std::uint32_t at) { return mod.relocate(at); }),
        read_settings(mod), [&mod](const std::string& line) {
            if (g_trace) mod.info(line);
        });

    mod.hook<openrac::rac2::Moby_GetHitMessage>(
        [&mod](auto original, std::uint32_t moby, std::uint32_t mask, std::int32_t keep) {
            const std::uint32_t hit = original(moby, mask, keep);
            if (hit != 0) {
                const auto source = mod.memory().read<std::uint32_t>(hit + 0x20u);
                g_tracker->hit_read(moby, source, shot_item(mod, source));
            }
            return hit;
        });
    mod.hook<openrac::rac2::Moby_RecordDeath>(
        [](auto original, std::uint32_t moby, std::int32_t flags, std::int32_t arg) {
            g_tracker->death(moby, [&] { original(moby, flags, arg); });
        });

    // A weapon's shots, so one that lands after a switch counts for the weapon that fired it.
    const bool shots =
        mod.on_weapon_fire([](void*, const openrac_weapon_shot* shot) {
            if (shot->slot >= 0) g_shots[shot->slot] = {shot->item, shot->oclass, shot->serial};
        })
        && mod.on_shot_end([](void*, const openrac_shot_end* end) {
               const auto it = g_shots.find(end->slot);
               if (it != g_shots.end() && it->second.serial == end->serial) g_shots.erase(it);
           });
    if (!shots) mod.warn("this OpenRAC reports no shots: some may count for the weapon in hand");

    mod.on_frame([&mod] {
        const int level = mod.loaded_level();
        if (level < 0) g_shots.clear();
        g_tracker->tick(level);
    });
    mod.on_settings([&mod] { g_tracker->set(read_settings(mod)); });
}

}  // namespace

OPENRAC_MOD_CPP("rac2-xp", "0.1.0", load)
