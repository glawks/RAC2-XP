// SPDX-License-Identifier: GPL-3.0-or-later
#include "tracker.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rac2xp {

Tracker::Ledger* Tracker::follow(std::uint32_t moby, std::uint32_t record) {
    const float health = m_game.read<float>(record);
    if (!std::isfinite(health)) return nullptr;

    const int moby_class = m_game.moby_class(moby), uid = m_game.uid(moby);
    auto [it, fresh] = m_ledgers.try_emplace(moby);
    Ledger& ledger = it->second;
    // A new enemy, another one in the same place in memory, or this one back at full health.
    const bool reborn = ledger.full > 0.0f && ledger.last < ledger.full && health >= ledger.full;
    if (fresh || ledger.moby_class != moby_class || ledger.uid != uid || reborn) {
        ledger = Ledger{};
        ledger.moby_class = moby_class;
        ledger.uid = uid;
        ledger.last = std::max(health, 0.0f);
        const float full = m_game.read<std::int16_t>(record + 4u);
        ledger.full = full > 0.0f ? full : ledger.last;
    }
    return &ledger;
}

int Tracker::silent_item(const Ledger& ledger) const {
    const int hand = m_game.held();
    return hand == kZodiac || hand == kSheepinator ? hand : ledger.latest;
}

void Tracker::settle(Ledger& ledger, std::uint32_t record) {
    const float now = std::max(m_game.read<float>(record), 0.0f);
    if (now < ledger.last) {
        const int item = ledger.pending >= 0 ? ledger.pending : silent_item(ledger);
        ledger.damage[static_cast<std::size_t>(item)] += ledger.last - now;
        ledger.latest = item;
    }
    ledger.last = now;
    ledger.pending = -1;
}

void Tracker::hit_read(std::uint32_t victim, std::uint32_t source, int shot_item) {
    const auto record = m_game.health_record(victim);
    if (record == 0 || !m_game.enemy(victim)) return;
    Ledger* ledger = follow(victim, record);
    if (ledger == nullptr) return;
    settle(*ledger, record);
    ledger->pending = m_game.item_of(source, shot_item);
}

void Tracker::tick(int level) {
    if (level != m_level) {
        m_level = level;
        m_ledgers.clear();
        m_enemies.clear();
    }
    if (level < 0) return;

    m_game.each_moby([this](std::uint32_t moby) {
        if (!m_game.enemy(moby)) return;
        const auto record = m_game.health_record(moby);
        if (record == 0) return;
        Ledger* ledger = follow(moby, record);
        if (ledger == nullptr) return;
        settle(*ledger, record);
        const int xp = m_game.kill_xp(moby);
        if (ledger->uid >= 0 && xp > 0 && ledger->full > 0.0f) {
            m_enemies[ledger->uid] = {static_cast<double>(xp), ledger->full};
        }
    });
}

double Tracker::toughness(const Ledger& ledger, std::uint32_t moby) const {
    std::vector<Enemy> level;
    level.reserve(m_enemies.size());
    for (const auto& entry : m_enemies) level.push_back(entry.second);
    const Enemy self{static_cast<double>(m_game.kill_xp(moby)), ledger.full};
    return multiplier(self, level_rate(level, m_settings.scaling), m_settings.scaling);
}

void Tracker::death(std::uint32_t moby, const std::function<void()>& game) {
    const auto record = m_game.health_record(moby);
    Ledger* found = record != 0 && m_game.enemy(moby) ? follow(moby, record) : nullptr;
    if (found == nullptr) {  // A crate, or an enemy without health.
        game();
        return;
    }

    settle(*found, record);
    Ledger ledger = *found;
    // Killed outright with health left (turned into a sheep, vaporised): the killer took the rest.
    if (ledger.last > 0.0f) {
        const int hand = m_game.held();
        const int named = m_game.read<std::uint8_t>(record + 0x17u);
        const int item = hand == kZodiac || hand == kSheepinator ? hand
                         : named < kItems                       ? named
                                                                : kOther;
        ledger.damage[static_cast<std::size_t>(item)] += ledger.last;
    }
    const double scale = toughness(ledger, moby);
    const int credited = m_game.read<std::uint8_t>(record + 0x17u);

    Shares before{};
    for (int i = 0; i < kItems; ++i) before[static_cast<std::size_t>(i)] = m_game.xp(i);
    const std::int32_t nanotech = m_game.nanotech_xp();
    game();
    m_ledgers.erase(moby);

    Shares gained{};
    std::int32_t pot = 0;
    int earners = 0;
    for (std::size_t i = 0; i < gained.size(); ++i) {
        gained[i] = m_game.xp(static_cast<int>(i)) - before[i];
        if (gained[i] <= 0) continue;
        pot += gained[i];
        ++earners;
    }
    // The last hit was no item's, so the game gave the XP to none.
    if (earners == 0 && credited >= kItems) pot = m_game.nanotech_xp() - nanotech;
    // No XP for this kill, or another mod has already moved it.
    if (pot <= 0) return;

    const auto scaled = static_cast<std::int32_t>(std::floor(pot * scale + 0.5));
    Shares shares{};
    std::int32_t shared = 0;
    // Two earners: one of the few enemies the game shares by its own tally.
    if (m_settings.share && earners < 2) {
        std::array<bool, kItems> can_earn{};
        for (int i = 0; i < kItems; ++i) can_earn[static_cast<std::size_t>(i)] = m_game.levels(i);
        shares = split(scaled, ledger.damage, can_earn, m_settings.spread_rest);
        for (const std::int32_t share : shares) shared += share;
    }
    // Nothing to share (a kill by the wrench alone): the game's own award, scaled.
    if (shared == 0) {
        for (std::size_t i = 0; i < shares.size(); ++i) {
            if (gained[i] > 0) {
                shares[i] = static_cast<std::int32_t>(std::floor(gained[i] * scale + 0.5));
            }
        }
    }

    std::string line = "kill: class " + std::to_string(ledger.moby_class) + ", health "
                       + std::to_string(static_cast<int>(ledger.full)) + ", game's XP "
                       + std::to_string(pot) + "/32 to item " + std::to_string(credited) + ", x"
                       + std::to_string(scale) + ";";
    for (int i = 0; i < kItems; ++i) {
        const auto at = static_cast<std::size_t>(i);
        const std::int32_t change = shares[at] - std::max(gained[at], 0);
        if (change != 0) m_game.add_xp(i, change);
        if (shares[at] > 0 || ledger.damage[at] > 0.0f) {
            line += " item " + std::to_string(i) + " damage "
                    + std::to_string(static_cast<int>(ledger.damage[at])) + " XP "
                    + std::to_string(shares[at]) + "/32;";
        }
    }
    if (m_trace) m_trace(line);
}

}  // namespace rac2xp
