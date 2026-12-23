// SPDX-License-Identifier: GPL-3.0-or-later
//
// The whole mod, loaded through its own entry points into a made-up port and game memory laid out
// as src/game.h says, on each disc. The game's award here is SetDeathBits' rule: all of the XP to
// the item of the last hit.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "game.h"
#include "openrac/games/rac2.hpp"
#include "rules.h"

extern "C" int openrac_mod_load(const openrac_api* api, openrac_mod* mod);

using namespace rac2xp;

namespace {

int g_failures = 0;
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c)) {                                                            \
            std::fprintf(stderr, "%s:%d: [%s] %s\n", __FILE__, __LINE__,       \
                         g_disc ? g_disc->version : "rules", #c);              \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

const Disc* g_disc = nullptr;
std::vector<std::uint8_t> g_memory(0x400000);
std::map<std::string, double> g_settings;
std::map<std::string, void*> g_hooks;
openrac_frame_fn g_frame = nullptr;
void* g_frame_user = nullptr;
openrac_weapon_fire_fn g_fire = nullptr;
openrac_shot_end_fn g_end = nullptr;
std::string g_failed;
int g_level = 1;

constexpr std::uint32_t kMobys = 0x300000u, kClasses = 0x320000u, kRing = 0x330000u;
constexpr int kLancer = 30, kBomb = 12, kWrench = 10;

template <class T>
void put(std::uint32_t at, T v) { std::memcpy(g_memory.data() + at, &v, sizeof v); }
template <class T>
T get(std::uint32_t at) {
    T v;
    std::memcpy(&v, g_memory.data() + at, sizeof v);
    return v;
}
std::uint32_t moby(int n) { return kMobys + 0x100u * static_cast<std::uint32_t>(n); }
std::uint32_t record(int n) { return 0x340000u + 0x40u * static_cast<std::uint32_t>(n); }
int xp(int item) { return get<std::int32_t>(g_disc->xp + 4u * static_cast<std::uint32_t>(item)); }
void hold(int item) { put<std::int32_t>(g_disc->hero + 0x1248u, item); }

// Moby 0 is the hero, 1 what is in his hand, 2 a shot; enemies from 3.
void make_enemy(int n, float health, int kill_xp) {
    const auto at = moby(n), vars = record(n) + 0x20u;
    put<std::uint8_t>(at + 0x20u, 1);
    put<std::uint32_t>(at + 0x24u, kClasses);
    put<std::uint16_t>(at + 0x34u, 0x20u);
    put<std::uint32_t>(at + 0x68u, vars);
    put<std::uint16_t>(at + 0xAAu, 2000);
    put<std::int16_t>(at + 0xB2u, static_cast<std::int16_t>(n));
    put<std::int16_t>(at + 0xB6u, static_cast<std::int16_t>(kill_xp));
    put<std::uint32_t>(vars, record(n));
    put<float>(record(n), health);
    put<std::int16_t>(record(n) + 4u, static_cast<std::int16_t>(health));
    put<std::uint8_t>(record(n) + 0x17u, 255);
}

template <class H>
typename H::fn hooked() {
    const auto it = g_hooks.find(H::id);
    return it == g_hooks.end() ? nullptr : reinterpret_cast<typename H::fn>(it->second);
}
std::uint32_t game_get_hit(std::uint32_t, std::uint32_t, std::int32_t) { return kRing; }
void game_death(std::uint32_t at, std::int32_t, std::int32_t) {
    const int amount = get<std::int16_t>(at + 0xB6u);
    const int item = get<std::uint8_t>(record(static_cast<int>((at - kMobys) / 0x100u)) + 0x17u);
    put(g_disc->nanotech_xp, get<std::int32_t>(g_disc->nanotech_xp) + amount);
    if (item != 255) put(g_disc->xp + 4u * static_cast<std::uint32_t>(item), xp(item) + amount);
}
void tick() { g_frame(g_frame_user); }

// Enemy n reads a hit from `source` and loses `damage`, named for `named` as the game would.
void hit(int n, std::uint32_t source, float damage, int named) {
    put<std::uint32_t>(kRing + 0x20u, source);
    hooked<openrac::rac2::Moby_GetHitMessage>()(moby(n), 0x10000u, 0);
    put<float>(record(n), get<float>(record(n)) - damage);
    put<std::uint8_t>(record(n) + 0x17u, static_cast<std::uint8_t>(named));
}
void hand_hit(int n, int item, float damage) {
    hold(item);
    hit(n, moby(1), damage, item);
}
void die(int n) { hooked<openrac::rac2::Moby_RecordDeath>()(moby(n), 0, 0); }

void start(std::map<std::string, double> changes = {}) {
    std::fill(g_memory.begin(), g_memory.end(), std::uint8_t{0});
    g_hooks.clear();
    g_failed.clear();
    g_level = 1;
    g_settings = {{"share_by_damage", 1}, {"wrench_share_to_guns", 1}, {"health_scaling", 0},
                  {"min_multiplier", 0.25}, {"max_multiplier", 4.0}, {"trace", 0}};
    for (const auto& change : changes) g_settings[change.first] = change.second;

    put<std::uint32_t>(g_disc->moby_table, kMobys);
    put<std::uint32_t>(g_disc->moby_table + 8u, moby(12));
    for (int n = 0; n < 12; ++n) put<std::uint8_t>(moby(n) + 0x20u, 0xFF);
    put<std::int16_t>(kClasses + 0x46u, 5);
    put<std::uint32_t>(g_disc->hero + 0x2290u, moby(0));
    put<std::uint32_t>(g_disc->hero + 0x1220u, moby(1));
    // Item n's version is row n; the guns have a next version, the wrench none.
    for (int i = 0; i < kItems; ++i) {
        const auto u = static_cast<std::uint32_t>(i);
        put<std::uint8_t>(g_disc->slot + u, static_cast<std::uint8_t>(i));
        put<std::int16_t>(g_disc->weapon_table + 0xE0u * u + 0x4Au, i == kWrench ? 0 : 1);
    }

    openrac_api api{};
    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = OPENRAC_MOD_API_MINOR;
    api.game = "rac2";
    api.version = g_disc->version;
    api.openrac_version = "0.0.0";
    api.platform = "test";
    api.memory = g_memory.data();
    api.log = [](openrac_mod*, int, const char*) {};
    api.fail = [](openrac_mod*, const char* why) { g_failed = why; };
    api.setting_bool = [](openrac_mod*, const char* k) { return g_settings.at(k) != 0 ? 1 : 0; };
    api.setting_int = [](openrac_mod*, const char* k) -> std::int64_t {
        return static_cast<std::int64_t>(g_settings.at(k));
    };
    api.setting_float = [](openrac_mod*, const char* k) { return g_settings.at(k); };
    api.hook = [](openrac_mod*, const char* id, const char* signature, void* mine, void** original) {
        namespace r = openrac::rac2;
        const bool read = std::strcmp(id, r::Moby_GetHitMessage::id) == 0;
        if (std::strcmp(signature, read ? r::Moby_GetHitMessage::signature
                                        : r::Moby_RecordDeath::signature) != 0) {
            return OPENRAC_HOOK_SIGNATURE;
        }
        *original = read ? reinterpret_cast<void*>(&game_get_hit)
                         : reinterpret_cast<void*>(&game_death);
        g_hooks[id] = mine;
        return OPENRAC_HOOK_OK;
    };
    api.on_frame = [](openrac_mod*, openrac_frame_fn fn, void* user) {
        g_frame = fn;
        g_frame_user = user;
        return OPENRAC_HOOK_OK;
    };
    api.on_settings = [](openrac_mod*, openrac_frame_fn, void*) { return OPENRAC_HOOK_OK; };
    api.on_weapon_fire = [](openrac_mod*, openrac_weapon_fire_fn fn, void*) {
        g_fire = fn;
        return OPENRAC_HOOK_OK;
    };
    api.on_shot_end = [](openrac_mod*, openrac_shot_end_fn fn, void*) {
        g_end = fn;
        return OPENRAC_HOOK_OK;
    };
    api.relocate_data = [](openrac_gaddr at) { return at; };
    api.loaded_level = []() { return g_level; };
    api.play_status = [](openrac_play_status*) { return OPENRAC_HOOK_OK; };
    api.moby_slot_of = [](openrac_gaddr at) { return static_cast<int>((at - kMobys) / 0x100u); };
    static openrac_api kept;  // The mod keeps the table's address.
    kept = api;
    openrac_mod_load(&kept, nullptr);
    CHECK(g_failed.empty());
    CHECK(g_hooks.size() == 2);
}

void rules() {
    Damage damage{};
    std::array<bool, kItems> guns{};
    guns[1] = guns[2] = guns[3] = true;
    damage[1] = damage[2] = damage[3] = 10.0f;
    const Shares even = split(100, damage, guns, true);
    CHECK(even[1] + even[2] + even[3] == 100);
    CHECK(even[1] >= 33 && even[1] <= 34);
    CHECK(split(0, damage, guns, true)[1] == 0);

    // Equal XP, health 10 to 90: the tough one gives nine times the weak one, the total unchanged.
    Scaling free;
    free.least = 0.01;
    free.most = 100.0;
    const std::vector<Enemy> two = {{100, 10}, {100, 90}};
    const double rate = level_rate(two, free);
    CHECK(std::fabs(multiplier(two[0], rate, free) - 0.2) < 1e-6);
    CHECK(std::fabs(multiplier(two[1], rate, free) - 1.8) < 1e-6);

    // With the default limits and a boss in the level, the others' total is still the game's.
    const Scaling limits;
    const std::vector<Enemy> level = {{100, 10}, {100, 10}, {100, 40}, {150, 60}, {400, 5000}};
    const double r = level_rate(level, limits);
    double sum = 0;
    for (std::size_t i = 0; i < 4; ++i) sum += level[i].xp * multiplier(level[i], r, limits);
    CHECK(std::fabs(sum - 450) < 1e-3);
    CHECK(multiplier(level[4], r, limits) <= 4.0);
    CHECK(multiplier(level[0], r, limits) >= 0.25);
    CHECK(level_rate({}, limits) == 0.0);
}

void game() {
    // glawks' case: 90% with a gun, the wrench finishes. The gun gets all of it, the wrench none.
    start();
    make_enemy(3, 100, 320);
    tick();
    hand_hit(3, kLancer, 90);
    tick();
    hand_hit(3, kWrench, 25);  // More than is left: only 10 count.
    die(3);
    CHECK(xp(kLancer) == 320 && xp(kWrench) == 0);
    CHECK(get<std::int32_t>(g_disc->nanotech_xp) == 320);

    // The same with the wrench's part lost.
    start({{"wrench_share_to_guns", 0}});
    make_enemy(3, 100, 320);
    tick();
    hand_hit(3, kLancer, 90);
    tick();
    hand_hit(3, kWrench, 25);
    die(3);
    CHECK(xp(kLancer) == 288 && xp(kWrench) == 0);

    // The original game, with everything off.
    start({{"share_by_damage", 0}});
    make_enemy(3, 100, 320);
    tick();
    hand_hit(3, kLancer, 90);
    hand_hit(3, kWrench, 10);
    die(3);
    CHECK(xp(kLancer) == 0 && xp(kWrench) == 320);

    // Two guns within one tick, and a hit the game ignored.
    start();
    make_enemy(3, 100, 400);
    tick();
    hand_hit(3, kLancer, 25);
    hand_hit(3, kBomb, 0);
    hand_hit(3, kBomb, 75);
    tick();
    tick();  // The death is recorded later, when the animation ends.
    die(3);
    CHECK(xp(kLancer) == 100 && xp(kBomb) == 300);

    // A shot in flight after a switch counts for the weapon that fired it; its place in memory,
    // once reused, does not.
    start();
    make_enemy(3, 100, 100);
    make_enemy(4, 100, 100);
    put<std::uint8_t>(moby(2) + 0x20u, 1);
    put<std::uint16_t>(moby(2) + 0xAAu, 777);
    put<std::uint32_t>(moby(2) + 0xB8u, moby(1));
    openrac_weapon_shot shot{};
    shot.item = 27;
    shot.slot = 2;
    shot.oclass = 777;
    shot.serial = 5;
    g_fire(nullptr, &shot);
    tick();
    hold(kLancer);
    hit(3, moby(2), 100, kLancer);
    die(3);
    CHECK(xp(27) == 100 && xp(kLancer) == 0);
    openrac_shot_end end{};
    end.slot = 2;
    end.serial = 5;
    g_end(nullptr, &end);
    hit(4, moby(2), 100, kLancer);
    die(4);
    CHECK(xp(27) == 100 && xp(kLancer) == 100);

    // The last hit was no item's: the game gives nothing, the gun that helped gets it.
    start();
    make_enemy(3, 100, 100);
    make_enemy(4, 100, 100);
    tick();
    hand_hit(3, kLancer, 50);
    tick();
    hit(3, moby(4), 50, 255);
    die(3);
    CHECK(xp(kLancer) == 100);

    // The wrench alone: no gun gets anything.
    start();
    make_enemy(3, 100, 100);
    tick();
    hand_hit(3, kWrench, 100);
    die(3);
    for (int i = 0; i < kItems; ++i) CHECK(xp(i) == (i == kWrench ? 100 : 0));

    // The Zodiac drains without posting a hit, and kills with health left.
    start();
    make_enemy(3, 300, 300);
    tick();
    hand_hit(3, kLancer, 100);
    tick();
    hold(kZodiac);
    put<float>(record(3), 80);
    tick();
    die(3);
    CHECK(xp(kLancer) == 100 && xp(kZodiac) == 200);

    // An enemy that comes back in the same place starts again; so does another level's.
    start();
    make_enemy(3, 100, 100);
    tick();
    hand_hit(3, kLancer, 50);
    tick();
    make_enemy(3, 100, 100);
    tick();
    hand_hit(3, kBomb, 100);
    die(3);
    CHECK(xp(kLancer) == 0 && xp(kBomb) == 100);
    make_enemy(3, 100, 100);
    tick();
    hand_hit(3, kLancer, 50);
    g_level = 2;
    tick();
    hand_hit(3, kBomb, 50);
    die(3);
    CHECK(xp(kLancer) == 0 && xp(kBomb) == 200);

    // Health scaling in play: equal XP, one enemy with nine times the health of the other.
    start({{"health_scaling", 100}, {"min_multiplier", 0.1}});
    make_enemy(3, 10, 100);
    make_enemy(4, 90, 100);
    tick();
    hand_hit(3, kLancer, 10);
    die(3);
    CHECK(xp(kLancer) == 20);
    hand_hit(4, kBomb, 90);
    die(4);
    CHECK(xp(kBomb) == 180);
    CHECK(get<std::int32_t>(g_disc->nanotech_xp) == 200);  // Nanotech XP is the game's.
}

}  // namespace

int main() {
    rules();
    for (const Disc& disc : kDiscs) {
        g_disc = &disc;
        game();
    }
    if (g_failures == 0) std::puts("rac2_xp: ok");
    return g_failures == 0 ? 0 : 1;
}
