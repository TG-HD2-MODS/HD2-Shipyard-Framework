# Making a ship

A ship is a HellForge mod with no code. Copy the [Drill Hall](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod/tree/main/ships/drill-hall), change its id and names, and you have a new one.

| File | What it is |
|---|---|
| `hellforge-mod.json` | the mod's id, name and version |
| `ship.txt` | what the ship is made of (below) |
| `hellforge-data.json`, `models/`, `textures/` | the rooms you see |
| `preview.png` | its picture in the menu, 1400 x 500 with a clear background |
| `card.png` | its card in the Acquisition Center, 2048 x 1024, if it is not free |
| `hellforge-warbonds.json`, `preview.img` | made by `ship.py shop`; never edit them |

## The quick way

The tool `ship.py` comes with Shipyard's source. Write a `layout.json` with your rooms, doors, stations and hellpods, then:

```
python tools/ship.py rooms ships/my-ship     makes the models, the solid walls and the lamps
python tools/ship.py shop  ships/my-ship     makes its price and its preview
python tools/ship.py check ships/my-ship     walks the ship and says what is wrong
python tools/ship.py pack  ships/my-ship out makes the zip to install
```

With modelled rooms, put them in a folder and use `ship.py art ships/my-ship <folder>` in place of `rooms`. The folder holds:

- one `.glb` for each room, in the layout's coordinates, with a node named `body`;
- `solids.json`: a list of `{"center": [x,y,z], "half": [x,y,z], "yaw": 0, "pitch": 0}`, in degrees, at least 0.5 m thick;
- for each material name, `<material>_albedo.png`, `<material>_mra.png` and `<material>_normal.png`;
- if you like, `lamps.json`: a list of `[x, y, z]`;
- if you like, a `glow` folder for lit screens, holograms and glass: `<room>.obj` for each room that has some, in the layout's coordinates and Z up, and `glow.dxbc`, the compiled shader that draws them all (HellForge's `transparent` shader host).

## ship.txt

One thing on each line. `#` starts a comment. Metres, Z up, +Y to the bow. If a line is wrong, the ship is refused and the log names the line.

| Line | Meaning |
|---|---|
| `ship 1` | always the first line |
| `name`, `about` | what the menu shows |
| `package a/b/rooms` | the data package its rooms are in |
| `origin x y z` | where the ship stands in the world; `0 0 500` without it. Nothing may be further than 1,800 m from 0 0 0 |
| `spawn x y z` | where the player appears |
| `look <unit> [x y z [yaw]]` | a room |
| `glow <unit> [x y z [yaw]]` | something lit in a room. If it is not there the ship is still boarded, and the log says so |
| `solid x y z hx hy hz [yaw pitch]` | a solid box: its middle, half its sizes, its turn. A tilted one is a ramp |
| `lamp x y z` | a lamp |
| `station <kind> x y z` | `war_table`, `armory`, `ship_management`, `control_center`, `arcade`, `deck_officer`, `service_tech`, `helm_1`, `helm_2`, `loadout` |
| `table <times> <top>` | the ship has a war table of its own at the `war_table` station: how many times as large as the game's (1 to 6) and how high its top is, in metres. The game's table is hidden inside it, the planet's hologram and the galactic map are shown over it at that size, and it can be used from every side. Model the table with nothing over it, about 1.5 m times that number from its middle to its rim |
| `hellpod x y z` | up to 8 |
| `prop <unit> <package> <mod or -> x y z yaw scale` | an aircraft or other extra. It is left out when its mod is not installed. The package is `-` for a unit the game has loaded aboard its own ship anyway. Several props for exactly the same place are tried in their order, until one is there |
| `price <currency> <amount> [<strike>]` | what the ship costs, one line for each currency. Without any, the ship is free |
| `sell <currency> <amount> <strike>` | a strike on sale that the ship does not need |

## Its price

```
price medals 200 broadside
price super-samples 60 siege_shell
sell forge-credits 300 fire_curtain
```

This ship costs 200 medals and 60 super samples, and the player gets a strike with each. The strike can be left out: `price medals 200` alone is fine.

| Currency | The most a price can be |
|---|---|
| `medals` | 250 |
| `requisition` | 50000 |
| `common-samples` | 500 |
| `rare-samples` | 250 |
| `super-samples` | 100 |
| `forge-credits` | 1000000 |

A ship has five `price` and `sell` lines at most. Run `ship.py shop` after changing one. HellForge only charges for what a warbond sells, so each line becomes an item of the ship's own warbond. A price without a strike hands over one requisition slip as that item. Once a ship is out, keep its mod id and its currencies: a purchase is remembered by them.

## Its preview

`python tools/hologram.py my-ship.glb ships/my-ship/preview.png` draws a model as a teal hologram, like the ones that come with Shipyard. Any picture of your own works as well. Without one the menu says NO PICTURE.

## Its orbital strikes

```
orbital broadside              its key, as `price` and `sell` name it
title Flagship Broadside
about What the loadout says.
code RLRLDD
blast 94 444 1.5 8 16 24       explosion and damage to copy, damage x, full damage, outer and shockwave radius (0: as copied)
shell 100                      projectile to copy
barrage 3 10 0.2 2.5           salvos, shells in each, seconds between shells, seconds between salvos
area 90 36                     metres across the throw, and along it
cooldown 240
uses -1                        -1: no limit
```

The numbers of explosions, damage and projectiles are HellForge's (`hellforge_content.h`). Once bought, a strike can be picked with any ship.
