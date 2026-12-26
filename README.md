# Shipyard

Pre-Release Build 8

Swaps the inside of your Super Destroyer for a whole other ship, chosen and bought from a menu made to look like the game's own Ship Management. Each ship is a mod of its own that you add beside this one.

**For HellForge 0.6.0-nightly.20261221.** Pre-Release Build 3 has run in the game: the menu, both ships, their solid floors, the moved stations and the way back all work.

![The ship menu, drawn outside the game with a stand-in font](docs/ship-menu.png)

## Using it

1. Install Shipyard and at least one ship, such as [Flagship](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod/tree/main/ships/flagship) or the free [Drill Hall](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod/tree/main/ships/drill-hall).
2. On your ship, open the Ship Management terminal and click the **SHIPS** tab, beside the game's own three. F4 opens the same menu anywhere on the ship.
3. Point at a ship to see it, with its price. Click it, then click **FLY THIS SHIP**.
4. Close the terminal. You are taken aboard once the ship has loaded.
5. Pick Super Destroyer to go back.

If the SHIPS tab covers something, drag it with the right mouse button. It stays where you leave it.

## Buying a ship

A locked ship shows its price, and what you have is at the top right. Hold the mouse on **PURCHASE**. HellForge takes the price and keeps the purchase in your profile, so it can't be undone.

A price in two currencies is paid as two purchases, one after the other, and nothing is paid unless you have enough of both. If the second one fails, the first stays paid and the menu shows what is left. Each part is also on sale on the ship's page in the Acquisition Center.

The game remembers your choice and brings you aboard after each mission.

## The OPTIONS tab

- **Terminals and crew.** Moved aboard, the war table, the armory and the officers come with you. A ship can have a larger war table of its own, with the planet's hologram and the galactic map over it. Left below, stand still on their marked places to open the same menus.
- **Hellpods.** Left below, stand on a hellpod's place to go down to the bridge and launch as usual. Open the menu and click GO BACK UP to return. Moved aboard, the pods themselves stand in the ship.
- **Lamps.** Turns the ship's lamps on or off.

An option counts from the next time a ship is brought alongside.

## With friends

Everyone needs the same mods. The host's ship is the one everybody flies on, whether or not a friend has bought it.

A ship with eight hellpods has room for eight players, but the game takes four. More than that needs a mod that raises the number of players.

## Adding a ship

See [MAKING-A-SHIP.md](MAKING-A-SHIP.md). A ship needs no code.

## The source

The ships are in [Helldiver Super Heavy Weaponry Overhaul](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod), with [the plan](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod/blob/main/docs/plan.md) and [the tests to do in game](https://github.com/TG-HD2-MODS/HD2-Super-Heavy-Weaponry-Overhaul-Mod/blob/main/docs/in-game-tests.md). This repo is the framework.

`tools/ship.py` makes, checks and packs ships, and `tools/hologram.py` draws their previews. `tests/run.sh <HellForge source folder> <clone of the overhaul>` runs every check outside the game and builds `shipyard.dll`, which is not in the repo.

## Credits

- Made by TG.
- Built on the [Developer Section](https://github.com/riggs11/deck-crew-developer-section) by **Riggs**, its original author, and the **Deck Crew Modding Team**: standing on solid floors and walls, the teleport, moving the ship's stations, and places that open menus. This is a modified version of those parts, not the original. See LICENSE and NOTICE.
- Runs on HellForge.
