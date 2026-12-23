# RAC2 XP

An [OpenRAC](https://openrac.dev) mod for Ratchet & Clank: Going Commando that changes how kills
give weapon XP. Discs: NTSC-U v1.01, PAL and NTSC-U v2.00.

| | Original game | With this mod |
|---|---|---|
| Who gets a kill's XP | The weapon that hit last. Finish with the wrench and it is lost. | Every weapon, by the health it took off. The wrench's part goes to the guns that helped. |
| How much | A fixed number per enemy, whatever its health. | Follows the enemy's full health, so tough enemies give more and one-hit enemies less. |

A level's total XP stays close to the original's: the mod looks at the enemies it has seen in the
level and picks the XP per point of health that gives the same total. An enemy with more than ten
times the usual health (a boss) is left out of that sum.

Not changed: nanotech XP, bolts, and the smaller rewards for killing the same enemy again. A kill
made with the wrench alone still gives no weapon XP. The few enemies whose XP the game already
splits by its own tally keep that split.

## Settings

| Setting | Default | |
|---|---|---|
| Share XP by damage | on | Off: the last hit gets it all. |
| Wrench's share goes to your guns | on | Off: the wrench's part is lost. |
| Scale XP by enemy health (%) | 100 | 0: each enemy keeps the original XP. |
| Least / Most XP multiplier | 0.25 / 4 | Limits for the weakest and toughest enemies. Set the least to 1 so no enemy gives less than in the original. |
| Log every kill | off | Damage and XP per weapon, in the game's log. |

They can be changed while the game runs.

## With other mods

- **Custom Weapon Framework:** put RAC2 XP *above* it in the Mods tab, so it runs on what this mod
  gives out. When stock guns and custom weapons both hurt an enemy, the custom weapon may still get
  more than its part.
- **NG++:** its XP bonuses are kept.

## Build

```sh
python3 tools/fetch_sdk.py          # the OpenRAC mod SDK sdk.lock pins, into .sdk/
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
python3 .sdk/openrac-mod-sdk-*/tools/package_mod.py build/package/rac2_xp -o dist
```

To release, push a tag with the manifest's version (`v0.1.0`): the workflow builds every platform
and publishes it.

## Code

`src/rules.h` is the arithmetic, `src/tracker.cpp` follows damage and gives out XP, `src/game.*`
holds the game's addresses and works out whose hit it was, `src/mod.cpp` connects them to OpenRAC.
The addresses and shot classes come from OpenRAC's rac2-decomp and NG++ (openrac-mods), and
following shots across a weapon switch from Custom Weapon Framework.
