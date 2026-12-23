// SPDX-License-Identifier: GPL-3.0-or-later
//
// Follows the health each item takes off each enemy, and shares out the XP when one dies.
//
// Damage is measured as the health that really went, not as the hits posted: the game ignores hits
// that come too soon after another, and a hit can be bigger than the health left. An enemy reads its
// hits one at a time (Moby_GetHitMessage) and then loses the health, so whatever is gone the next
// time the mod looks was that hit's.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>

#include "game.h"
#include "rules.h"

namespace rac2xp {

struct Settings {
    bool share = true;         // Off: the last hit gets it all, as in the game.
    bool spread_rest = true;   // The wrench's part goes to the guns that helped.
    Scaling scaling;
};

class Tracker {
public:
    using Log = std::function<void(const std::string&)>;
    Tracker(Game game, Settings settings, Log trace)
        : m_game(std::move(game)), m_settings(settings), m_trace(std::move(trace)) {}

    void set(const Settings& settings) { m_settings = settings; }

    // An enemy is about to read the hit at `hit` (a hit ring entry); `shot_item` as Game::item_of.
    void hit_read(std::uint32_t victim, std::uint32_t source, int shot_item);

    // After each game tick, in level `level` (-1: none).
    void tick(int level);

    // The death of `moby` is being recorded: `game` is the game's own award.
    void death(std::uint32_t moby, const std::function<void()>& game);

private:
    struct Ledger {
        int moby_class = 0;
        int uid = 0;
        float last = 0.0f;   // Health when last looked at.
        float full = 0.0f;
        int pending = -1;    // The item of the hit read since, -1 none.
        int latest = kOther; // The last item that took health.
        Damage damage{};
    };

    Ledger* follow(std::uint32_t moby, std::uint32_t record);
    void settle(Ledger& ledger, std::uint32_t record);
    // Who takes health without posting a hit: the Zodiac and the Sheepinator, else the last to hit.
    int silent_item(const Ledger& ledger) const;
    double toughness(const Ledger& ledger, std::uint32_t moby) const;

    Game m_game;
    Settings m_settings;
    Log m_trace;
    int m_level = -1;
    std::unordered_map<std::uint32_t, Ledger> m_ledgers;  // By moby address.
    std::unordered_map<int, Enemy> m_enemies;             // This level's, by save id.
};

}  // namespace rac2xp
