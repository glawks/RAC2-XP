// SPDX-License-Identifier: GPL-3.0-or-later
//
// The XP arithmetic alone: nothing here touches the game, so tests/rules_test.cpp can check it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rac2xp {

inline constexpr int kItems = 56;     // The game's item ids: 0 to 55.
inline constexpr int kOther = kItems; // Damage from no item (another enemy, the level).

// Health taken off one enemy, by the item that took it; the last entry is kOther.
using Damage = std::array<float, kItems + 1>;
using Shares = std::array<std::int32_t, kItems>;

// Splits `pot` between the items `can_earn` allows, by damage. The rest of the damage (the wrench,
// say) gives its part to them too when `spread_rest`, otherwise that part is lost. The shares add up
// to exactly what is given out. All zero when no such item did damage.
inline Shares split(std::int32_t pot, const Damage& damage,
                    const std::array<bool, kItems>& can_earn, bool spread_rest) {
    Shares out{};
    double earners = 0.0, all = 0.0;
    for (std::size_t i = 0; i < damage.size(); ++i) {
        all += damage[i];
        if (i < can_earn.size() && can_earn[i]) earners += damage[i];
    }
    if (pot <= 0 || earners <= 0.0) return out;

    const double given = spread_rest ? pot : std::floor(pot * (earners / all) + 0.5);
    std::int32_t left = static_cast<std::int32_t>(given);
    std::array<double, kItems> part{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (!can_earn[i] || damage[i] <= 0.0f) continue;
        const double exact = given * (damage[i] / earners);
        out[i] = static_cast<std::int32_t>(exact);
        part[i] = exact - out[i];
        left -= out[i];
    }
    // What rounding down left, a unit each to the largest fractions.
    for (; left > 0; --left) {
        const auto at = std::max_element(part.begin(), part.end()) - part.begin();
        ++out[static_cast<std::size_t>(at)];
        part[static_cast<std::size_t>(at)] = -1.0;
    }
    return out;
}

// One enemy of the level: the XP the game gives it, and its full health.
struct Enemy {
    double xp = 0.0;
    double health = 0.0;
};

struct Scaling {
    double strength = 1.0;  // 0: the game's XP; 1: XP follows health alone.
    double least = 0.25;    // Limits on what a kill's XP is multiplied by.
    double most = 4.0;
};

// What an enemy's XP is multiplied by when XP per point of health is `rate`.
inline double multiplier(const Enemy& enemy, double rate, const Scaling& s) {
    if (enemy.xp <= 0.0 || enemy.health <= 0.0 || rate <= 0.0 || s.strength <= 0.0) return 1.0;
    const double raw = std::pow(rate * enemy.health / enemy.xp, s.strength);
    return std::clamp(raw, s.least, std::max(s.least, s.most));
}

// The XP per point of health at which killing every enemy of `level` once gives the total the game
// gives. An enemy with over ten times the median health (a boss) is left out, so that it does not
// drain the others' XP. When the limits make the total impossible, the nearest possible.
inline double level_rate(const std::vector<Enemy>& level, const Scaling& s) {
    std::vector<double> healths;
    for (const Enemy& e : level) {
        if (e.xp > 0.0 && e.health > 0.0) healths.push_back(e.health);
    }
    if (healths.empty()) return 0.0;
    const auto middle = healths.begin() + static_cast<std::ptrdiff_t>(healths.size() / 2);
    std::nth_element(healths.begin(), middle, healths.end());
    const double limit = *middle * 10.0;

    std::vector<Enemy> usual;
    double total = 0.0, low = 1e300, high = 0.0;
    for (const Enemy& e : level) {
        if (e.xp <= 0.0 || e.health <= 0.0 || e.health > limit) continue;
        usual.push_back(e);
        total += e.xp;
        low = std::min(low, e.xp / e.health);
        high = std::max(high, e.xp / e.health);
    }
    // At `low` nobody gains and at `high` nobody loses: the answer is between, and the sum only
    // grows with the rate.
    for (int step = 0; step < 50; ++step) {
        const double rate = std::sqrt(low * high);
        double sum = 0.0;
        for (const Enemy& e : usual) sum += e.xp * multiplier(e, rate, s);
        (sum < total ? low : high) = rate;
    }
    return std::sqrt(low * high);
}

}  // namespace rac2xp
