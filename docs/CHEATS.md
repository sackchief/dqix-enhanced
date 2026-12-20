# Cheats and codes

*Cheats > All cheats and codes...* and *Cheats > Battle cheats...* are by
mogelpeter. *Cheats* below them in the menu are the quick cheats by Duwang2
(`runtime/cheats.c`; the USA and European versions since v36.9).

## How it fits together

- **`cheats/codes/`**: the cheats, one file each, made by hand and tried
  out, plus `r4-YDQE.txt` and `r4-YDQP.txt`, the Action Replay codes of an R4
  cheat database for the USA and European games.
- **`cheats/about.tsv`**: the long description of a cheat, shown when it's
  chosen with *Explanations* on. **`cheats/verified.txt`**: the database codes
  an automatic test confirmed (the others are marked "untested").
- **`tools/cheats/catalog.py`**: run by the build (`tools/build-game.sh`)
  after the code is recompiled. It works every code out against the player's
  own ROM and writes `game/cheats/catalog.txt`, which the menu reads:
  - **live**: it only changes the game's data, or instructions that can be
    switched while the game runs: it works while you play;
  - **blocked**: it can't work on a PC or can't be checked (DS hardware, a
    routine of its own, a jump out of the game's code...): it isn't offered.
- **`tools/cheats/livepatch.py`**: the functions code mods change. The build
  wraps them (`build/cheats-wrap.txt`, added to `wrap.txt`'s lines); while a
  code mod is on, its function runs in the ARM interpreter with the mod's
  instruction put in (`runtime/livepatch.c`). The first build recompiles
  those functions a second time.
- **The game** (`runtime/mod_cheats.c`, `ar_engine.h`): a cheat travels in
  the player's input stream, 16 bits a frame (bit 30 of the input word), so
  every PC of a session carries it out on the same frame. The Action Replay
  engine runs the codes that are on once a frame, and only ever writes the
  DS's main RAM. Some cheats write "switches", addresses that aren't memory
  (`0x02F5A5A0` and up), which `lowexp.c`, `vanish.c`, `noflee.c`,
  `firststrike.c`, `forcebtl.c` and `challenges.c` read in the game's
  functions they hook (`wrap.txt`).
- **The menu** (`runtime/mod_cheatmenu.c`, `mod_cheatcore.h`): made of the
  in-game menu's lists. What is on is kept in `game/cheats/on.txt`.

## Your own R4 cheat database (usrcheat.dat)

If you have an R4 cheat database of your own (`usrcheat.dat`, as R4 cards,
TWiLight Menu++ and nds-bootstrap use), put it in the game's `cheats` folder
(`game\cheats\usrcheat.dat`) and build the game again (BUILD.bat or the
launcher's rebuild). Its codes for your ROM (found by its game code, USA or
European) are added to the Cheats window after the list that comes with the
game, each sorted and checked like the others; the ones the list has already
are left out, and each added one says *(From your usrcheat.dat.)*. Folders
the window doesn't know get a page of their own. `tools/cheats/usrcheat.py`
reads the file (`usrcheat.py <usrcheat.dat> YDQE` prints the USA game's codes
as text).

## A cheat of your own

A text file in `cheats/codes/`, then build the game again:

```
# name: Gold always 9,999,999
# mode: always
# category: Experience & gold
# about: Keeps the gold you carry at the maximum.
020F6D48 0098967F
```

- `mode`: `always` (on until switched off), `once` (a button: *Use*) or
  `both`.
- The lines are Action Replay DS codes, as in any R4 list.
- A code mod changes an instruction instead: `patch <address> <the ROM's
  instruction> <the new one>` (USA addresses; the European ROM's are worked
  out). The catalog checks the ROM has that instruction there.

## The battle overlay

*Cheats > Battle overlay* (off by default, `battle_overlay` in `settings.ini`)
draws on the 3D picture in a battle (Enhanced mode), in the window's own
layer, so it is there in fullscreen too:

- a plate for every enemy with its name (in the game's language), its HP and
  a bar that goes green, yellow, red; under it a chip for every status it is
  under (asleep, poisoned, stunned, confused) and for each of the eight
  effects that is up (green) or down (red): attack, defence, agility, charm,
  magical might, magical mending, magic and breath resistance;
- an *Effects* button in the picture's top right corner. It opens a panel:
  pick a party member or an enemy, then what to do to it. A click does what
  the same *Battle cheats* entry does, so it works while playing together
  the same way.

The panel is drawn the way the in-game menu is (its windows, colours,
buttons, tick and pointer). A status is added to the ones the fighter is
already under (sleep on a poisoned enemy keeps the poison). *All buffs*,
*All debuffs*, the statuses and *Effects last* are one switch each
(`02F5A62C`, `mc_effect` in `runtime/mod_cheats.c`), so they take effect the
moment they are clicked instead of after seconds of cheat words.

`runtime/mod_hud.c` draws it, `mod_hud_scan` (`runtime/mod_cheats.c`) reads
what it shows from the console's RAM, `gpu3d_camera` (`runtime/gpu3d.c`) says
where the enemies stand on the picture, and the names come from
`game/cheats/monsters-lang.tsv`, which the build makes from your ROM
(`tools/cheats/catalog.py`).

## Playing together

Each player's cheats work on their own console, on every PC. A guest takes
the host's cheats while the session runs (theirs come back after it).
Options that only count when the game starts (*Instant loading*, *Metal
slimes only*) stay off in a session, on every PC alike. The quick cheats
below the line are off while playing together.
