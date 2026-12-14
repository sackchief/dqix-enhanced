# DQIX Enhanced

[![Join the Discord](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fdiscord.com%2Fapi%2Fv10%2Finvites%2FCczgRv36NK%3Fwith_counts%3Dtrue&query=%24.approximate_member_count&label=Discord&suffix=%20members&logo=discord&logoColor=white&color=5865F2&style=for-the-badge)](https://discord.gg/CczgRv36NK)

[![Daily players](https://img.shields.io/endpoint?url=https%3A%2F%2Fdqix-relay.dqix-relay-7k2.workers.dev%2Fbadge&style=for-the-badge)](https://dqix-relay.dqix-relay-7k2.workers.dev/stats)

**Dragon Quest IX: Sentinels of the Starry Skies, as a native PC game.**

This project turns your own copy of Dragon Quest IX (the USA or European DS
cartridge's ROM) into a real PC program, built on your PC from your ROM. Nothing
from the game is included here: no code, no graphics, no music. It isn't an
emulator running the DS's code. The game's code has been recompiled into
native PC code, with the DS's hardware rebuilt around it. So it can play
exactly like the original, and it can also do things the DS never could.

Join over 1,000 players on Discord: https://discord.gg/CczgRv36NK for
help, news, and friends to play with.

## Why DQIX Enhanced

- **The original Dragon Quest IX recompilation.**
- **Play together online.** Tag mode and co-op with up to 4 friends over the
  internet, joining with a code.
- **The online world, restored.** A built-in Nintendo Wi-Fi replacement and
  DQVC, with the downloadable quests and special guests, even offline.
- **Exactly like the DS, or better.** Classic mode matches a real DS pixel for
  pixel; Enhanced draws the 3D up to 12x sharper, with HD text and mods.
- **Play on one screen.** Widescreen turns the DS's two screens into one wide
  view of the world, with the other screen small in a corner or hidden, and
  **Dynamic Widescreen**, the default, keeps the map in the corner while the
  game's own windows, menus and battle panels move clear of it.
- **Always improving.** Contributors add new features and fixes frequently:
  Linux, macOS, HD text and more.
- **Built from your own cartridge.** Nothing from the game is included, and
  it runs natively on Windows, Linux (beta) and macOS (experimental), with
  the Steam Deck on the way.

## Screenshots

Left: the game as on the DS. Right: Enhanced mode with Dynamic Widescreen,
the 3D drawn at your monitor's resolution and wider than
the DS's screen.

<table>
<tr><th>Like the DS</th><th>Enhanced, Dynamic Widescreen</th></tr>
<tr>
<td><img src="docs/images/ds-4.jpg" alt="The menu on the DS screens"></td>
<td><img src="docs/images/enhanced-4.jpg" alt="The menu in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">Exploring: the field fills the screen, the map stays in the top left, and the game's own windows move right, clear of it.</td></tr>
<tr>
<td><img src="docs/images/ds-5.jpg" alt="Equip on the DS screens"></td>
<td><img src="docs/images/enhanced-5.jpg" alt="Equip in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">Equip: the background fills the window, and the item's details are laid out down the left beside your hero.</td></tr>
<tr>
<td><img src="docs/images/ds-6.jpg" alt="The main menu on the DS screens"></td>
<td><img src="docs/images/enhanced-6.jpg" alt="The main menu in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">The main menu: both screens stacked in the middle, framed by custom artwork of the sky and the tower.</td></tr>
<tr>
<td><img src="docs/images/ds-3.jpg" alt="Choosing commands on the DS screens"></td>
<td><img src="docs/images/enhanced-3.jpg" alt="Choosing commands in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">Choosing commands: the party's panels stacked in the bottom left over the battle, see-through with solid lines.</td></tr>
<tr>
<td><img src="docs/images/ds-2.jpg" alt="An attack on the DS screens"></td>
<td><img src="docs/images/enhanced-2.jpg" alt="An attack in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">While the attacks play: each panel shrinks to the name and HP/MP, and the battle messages move clear of them.</td></tr>
<tr>
<td><img src="docs/images/ds-1.jpg" alt="Experience earned on the DS screens"></td>
<td><img src="docs/images/enhanced-1.jpg" alt="Experience earned in Dynamic Widescreen"></td>
</tr>
<tr><td colspan="2">After the battle: the experience window big and see-through over the scene.</td></tr>
</table>

## Features

**The game as it was**
- **Classic mode**: every frame exactly as a DS draws it, checked pixel for
  pixel against a reference DS emulator, with the DS's own sound and timing.
- Your whole adventure: the story, alchemy, grottoes, Quester's Rest, and
  the downloadable quests and special guests.
- Saves in the DS's own format, so they work with save editors and tools.

**Better than the DS**
- **Enhanced mode**: the 3D drawn on your graphics card at up to 12x the
  DS's resolution, or Auto: as sharp as your monitor shows it, and
  optional smooth textures. Switch between Classic and Enhanced at any
  time (F5).
- **The DS Lite look** (on at first): a screen filter with the DS Lite's
  colours, pixel grid, motion blur and backlight levels, and the screens
  inside a photo of a real DS Lite (or a drawn one in six colours), even at
  actual size. F6 switches the screen filter, F7 the console.
- Any window size, fullscreen, screens stacked or side by side, and sharp
  pixel scaling. F9 swaps the screens.
- **Two windows**, one screen in each, for two monitors, each one
  fullscreen if you like. In widescreen, the map can go in its own window
  so the field is clean.
- Keyboard, mouse (as the touch screen) and gamepads, every key and button
  changeable (Game > Controls). Tab turns fast forward on and off (a ▶▶▶ in the corner shows it; `fast_forward = hold` in settings.ini to hold it instead).
- Reset without closing the game, and a volume slider.
- The game's own icon (the one the DS menu shows), made from your ROM.

**Presets** (the Presets menu: one choice sets the graphics and the screens
together; every part can still be changed on its own)
- **Dynamic Widescreen** (Enhanced, 4x; a new install starts with it): the
  field fills the screen and never moves; the map stays top left and the
  game's own windows move right, clear of it, with dialogue in the middle;
  screens of their own show 4:3; in battles the party's panels sit stacked
  in the bottom left.
- **Basic Widescreen** (Enhanced, 4x): the action drawn wider than the DS's
  screen, so you see more of the world left and right. Single monitor: the
  other screen (the map, the battle commands) small in a corner (pick the
  corner, size and how see-through it is, also from a controller). Dual
  monitor: the other screen in a window of its own.
- **Classic Mode**: the DS's own graphics, exactly: stacked, stacked inside
  a DS Lite, side by side, the small screen in the corner, or one screen on
  each of two monitors.
- **Walk in any direction with the left stick** (on at first): the stick
  steers like the DS stylus while you walk around, instead of the D-pad's 8
  directions (without the stylus's arrow on the screen).
- **Free camera** (Presets menu): L and R turn the camera everywhere, also in the towns and
  dungeons where the game keeps it still, inside camera zones (a courtyard
  seen from far above), on the boat, and all the way round (the right stick
  too, wherever the camera takes L/R). Some places
  were only made to be seen from the usual angles; from others, walls or
  floors may be missing. While it is on, the back of one-sided walls, bushes
  and trees is drawn too (`free_camera_both_sides = 0` in settings.ini to
  compare with the DS's way); what was never modelled stays missing. Off
  while playing together. (It changes seven instructions of the field
  camera, `func_020a212c` and `func_020a299c`, while recompiling:
  `patches.txt`, `... if free_camera`. Four of them are what the "Dragon
  Quest IX - Complete" ROM hack's camera changes in memory while the game
  runs, which the recompiled code never reads; that hack's camera stays
  still inside camera zones.) **Zoom**: the mouse wheel, the right stick
  up/down, or E (closer) and R (further) (Game > Controls) bring the camera
  from 40% to 300% of the game's distance; further than usual, the distance
  fog is left out (it is set up for the usual distance). **L+R together**
  is the game's own recentring (the camera swings back behind the hero, or
  to the map's own angle where the DS keeps it fixed), here 1.25 times as
  fast; it also sets the zoom back to 100%. Inside a camera zone, where the
  game's recentring doesn't run, L+R swings the camera back to the zone's
  own angle. On the keyboard, C does L+R in one key (Game > Controls:
  "Camera back to the game's angle"). **Cutscenes**: while a scene plays (the game's free-to-walk
  byte 02109da4 is 2 and the next byte 1), L/R follow the game's own locks
  and the zoom doesn't change; once the scene's own camera takes over (the
  field camera stops), walls are drawn one-sided as on the DS, so a scene
  camera standing behind a wall still sees through it. Your angle and zoom
  stay as they were and apply again afterwards. The game's own
  placing of the camera (`func_0202e5d8`, in `wrap.txt`) is followed by
  scaling its offset from the point it looks at, for the field camera only;
  the game's stored height and distance stay as they are.
- **Camera at its usual distance everywhere** (Presets menu): some places (a courtyard, a
  square) have a camera of their own that pulls far away and high up as you
  walk in; with this on the camera stays as it is everywhere else. Off while
  playing together. (The field camera blends towards a place's camera zone in
  `func_020a299c`; one instruction, `patches.txt`, `... if camera_no_zoom`,
  makes it never count the hero as inside one.)
- **Single screen**: one screen as big as it gets, switched with a trigger.
- **Transmog** (Mods menu): a character looks as if they wore other
  equipment, while what they really wear and every number stay the same:
  up to 10 outfits, each a text file in `mods/transmog` to import and
  export, put on any party member (see [docs/MODS.md](docs/MODS.md), or
  Mods > How transmog works in the game).
- **Cheats** (Cheats menu): *All cheats and codes* has hundreds of cheats
  and Action Replay codes, each checked against your own ROM when the game
  is built: party, battle, items, alchemy, speed and the camera, battling any
  monster or boss you choose, and challenges that make the game harder. They
  switch while you play, work with the USA and European versions, and also
  while playing together. *Battle cheats* heals, buffs, revives or defeats
  any fighter in a battle, and *Battle overlay* (off until ticked) puts a life bar and the
  status icons under every enemy on the picture, with an *Effects* button
  that opens the same buffs, debuffs, sleep and the rest for one fighter with
  a click (by mogelpeter). Below them, quick cheats for the
  USA version: infinite HP and MP, every stat at 999, first strikes,
  critical hits, tension, metal battles, max gold, 99 of every item (by
  Duwang2). How the cheats work, and how to add your own:
  [docs/CHEATS.md](docs/CHEATS.md).
- **Save slots** (Game > Save file): up to ten adventures side by side, each
  its own save file. Pick one and the game starts again with it; start a new
  adventure in an empty slot, copy one, or import a save from an emulator
  into a slot of its own.

**Multiplayer, from anywhere**
- **Tag mode** (canvassing for guests) and **co-op** (visiting and inviting
  through Pavo) with up to 4 players, over the internet: friends don't need
  to be in the same room.
- The game sets up your router by itself where it can (UPnP), and the host
  gets a window with the address to send to friends.

**DQVC and downloads, offline**
- **Sellma's DQVC shop is back**, with the original 52 weekly sales on their
  original calendar. New stock arrives every day, every player gets their
  own shop, and friends visiting your world can shop at yours.
- The downloadable quests arrive through Sellma like in 2010, from a small
  server built into the game: no internet connection or extra files needed.
- An option to unlock all downloadable quests and special guests at once.

**Easy to keep up to date**
- The game tells you when a new version is out and updates itself
  (Help > Check for updates). Choose *stable* (tested) or *nightly* (the
  newest work).
- F10 saves a bug report with a screenshot and everything needed to
  replay what happened.

## Getting started

You need your own Dragon Quest IX cartridge's ROM (`.nds`; the USA or
European version, others can be tried; the European one plays in the language
chosen in Game > Language), Windows 10 or 11 (64-bit), about 3 GB of free space, and the internet the
first time.

**The easiest way: [RecompLauncher](https://recomplauncher.com/game/dqix-enhanced).**
Pick DQIX Enhanced there, choose your ROM, and it builds, starts and updates
the game for you (Windows and Linux).

Or install it yourself:

1. Download the latest **stable** release from the
   **[Releases page](https://github.com/sackchief/dqix-enhanced/releases)**
   (*Source code (zip)*) and unzip it. The **Nightly** release there is the
   newest work, less tested.
2. Double-click **`Install Dragon Quest IX.bat`**. A setup window walks you
   through it: choose your ROM (the `.nds`, or a `.zip` with it inside; it
   says which version it is), where to put
   the game (your Documents by default), and shortcuts on the desktop and in
   the Start menu. It then installs the free build tools (MSYS2) and builds
   the game: 10-20 minutes the first time. Press **Play now** at the end.
3. Next time, start it from the desktop or the Start menu. It is listed in
   Settings > Apps, where it can be uninstalled (your saves are kept unless
   you say otherwise). To pin it to the taskbar, right-click the shortcut.

Prefer no window? Put your ROM in the `rom` folder and double-click
**`BUILD.bat`** instead; the game appears in the `game` folder
(`game\dqix.exe`).

**Already have MSYS2?** The installer finds it on any drive and only adds
what's missing. If it doesn't (an unusual place), put its folder (for
example `D:\tools\msys64`) in a file named `msys2-path.txt` next to
`BUILD.bat`. An old MSYS2 is updated or repaired; if it can't be, the
installer asks before installing a fresh one, and keeps the old one renamed.

Your save (`dqix.sav`) and settings (`settings.ini`) live in the `game`
folder. **Don't share the `game` or `build` folders**: they contain the game.

## Controls

| DS | Keyboard | Gamepad |
|---|---|---|
| D-pad | arrow keys | D-pad / left stick |
| A / B / X / Y | X / Z / S / A | right / bottom / top / left button (by position, on any controller) |
| L / R (turn the camera) | Q / W | shoulder buttons, or the right stick while walking |
| (Free camera: closer / further) | E / R, mouse wheel | right stick up / down |
| (Camera back to the game's angle: L+R) | C (or Q+W) | both shoulder buttons |
| START / SELECT | Enter / Right Shift | Start / Back |
| touch screen | left mouse button on the bottom screen | |

Every setting is in the **menu bar** at the top of the window, and
**Game > Controls** changes any key or button. Handy keys: Tab (on/off) fast
forward, P pause, Ctrl+R reset, - / = volume, F5 Classic / Enhanced, F2
layout, U single screen, F9 swap the screens, K / I / O the widescreen small
screen's corner, size and opacity, F11 fullscreen (double-click outside the
touch screen to leave it), F12 screenshot (the window as you see it, in the
`screenshots` folder), F10 bug report. On a controller:
the triggers for single screen and swap, the stick clicks for the small
screen's corner and opacity, Start+Select+L+R held to reset.

## Playing with friends

Everyone needs the same version of the game.

1. Save your adventure first: the game restarts for a session.
2. One player hosts: *Wireless > Play with friends far away > Host*. A window
   shows the address to send to your friends, with a Copy button.
3. The others choose *Join a friend* and paste that address.
4. When everyone is in the host's list, the host presses **Start the game**.

Then play as you would with DSes side by side: canvass for guests with
Erinn, or visit and invite through Pavo.

Joining with a code goes through DQIX Enhanced's own relay, which only
serves DQIX Enhanced's newest version: older versions are asked to update.

If friends can't connect, the host's router didn't open the port by itself.
Either forward TCP port 27900 to the host's PC, or all join a free virtual
LAN (Tailscale, ZeroTier or Radmin VPN) and use the host's address there.

**Chat**: while playing together (and in the lobby), a chat tab sits at the
bottom left: open it to see everyone's names and messages. Click the line at
its bottom to type, and press Enter (or the arrow beside it) to send. The
arrow at its top folds it back into the tab, which shows how many messages
are new. Click a name to mute that player. With a controller: *Wireless > Play
with friends far away > Chat*. Messages aren't saved anywhere, and they're
never in bug reports or screenshots.

**Open rooms**: to play with anyone, choose *Open to anyone* when hosting and
write a short note ("grotto farming", "story, chapter 5"). Your room is then
listed in *Wireless > Play with friends far away > Browse open rooms* until
the session starts, and anyone on the same version can join it. In open
rooms the chat hides rude words, the host can remove a player (*Remove a
player*), and your save is copied to the `backups` folder before you play.

No one to play with yet? The players' Discord is the place to find people:
*Wireless > Play with friends far away > Find people to play with*, or the
*Join the Discord* button while you host.

## The player count

When the game starts, it tells DQIX Enhanced's relay that it's being played,
so we know roughly how many people play. It sends only:

- the version (like v36.2), the system (Windows, Linux, Steam Deck or Mac)
  and the game's region (USA or Europe);
- whether research mode is on (yes or no);
- a random number the relay gave it the last time, so each game is counted
  once. The relay replaces a game's number with a new one once it's a day
  old, and deletes a number nobody has used for 24 hours.

No names, no saves, nothing about you or your PC is sent or kept. The badge
at the top is how many games were played in the last 24 hours; the relay's
`/stats` page (click the badge) also has each day's totals, and how many
players have research mode on. To turn it off:
*Help > Count me in the daily player count* (or `player_count = 0` in
`settings.ini`).

## Research mode

DQIX Enhanced already plays the whole game, but most of Dragon Quest IX's
code is still a mystery: we run it without fully understanding it. A
**decompilation** turns it into readable instructions we can study and
rewrite, which opens up everything: the core gameplay, new places and quests
inside the game world, multiplayer the DS never allowed, and fixes deep inside
the game.

You can help just by playing. The game asks once (a new player the second
time they start it) whether to turn on **research mode**. With it on, each
time you close the game it sends a recording of that session to the
project's relay, so we can replay it exactly and see how the game's code
behaves. "Research mode" shows in the window's title while it's on.

**What's sent:** your button presses, and the save you started from and
ended with, with every character's name and every tag-mode guest's name
replaced. Also the settings a replay needs (like the language and the mode,
never your name), a list of the game's functions that ran, and which map
you were on and when you were in a battle, frame by frame (the same as a
replay of the session shows, without replaying it). Nothing else
from your PC: no screenshots, no files, nothing about you. It's anonymous,
so sessions can't be traced back to you, or deleted later one by one.
Short sessions, sessions with cheats on and sessions with friends aren't
sent. Turn it on or off any time: *Help > Research mode*
(*Help > About research mode* explains it again).

## Updating

The game checks for a new stable version when it starts and asks before
changing anything. *Help > Check for updates* shows both the stable and the
nightly version, so you can choose either. An update downloads the new
version of this project, builds the game again from your ROM, and restarts.
Your saves and settings are kept, and the previous version is kept
in the `update` folder (`update\rollback.bat` goes back to it).

## What's next

The plans (more multiplayer options, hand-written DQVC news, widescreen and
more) are in [ROADMAP.md](ROADMAP.md).

## If something goes wrong

Press **F10** in the game: it saves a report in `game\reports\` with a box
to describe what happened. For multiplayer problems, also include
`game\session\front.log`.

**Windows Defender deletes the game or calls it a virus?** The game is built
on your own PC, so your copy of `dqix.exe` is new to Microsoft and has no
signature, and Defender is wary of programs it has never seen, more so of
ones that go online (playing together, the player count, research mode).
It's a false alarm (often named `Trojan:Win32/Bearfoos.A!ml`: the `!ml`
means a guess, not a known virus). To keep it from happening again, add the game's folder
as an exclusion: Windows Security > Virus & threat protection > Manage
settings > Exclusions > Add an exclusion > Folder. If Defender took the exe,
restore it from Protection history, or run the build again. It helps us if
you tell us the name Defender gave it (shown in Protection history, such as
`Trojan:Win32/...`).

Questions, or stuck? Ask on the [Discord](https://discord.gg/CczgRv36NK).

## How this relates to the DQIX decompilation project

A big thank you to the [Dragon Quest IX decompilation project](https://github.com/DQIX/dqix-decomp)
(DQIX/dqix-decomp) and everyone who works on it. Its goal is to rebuild the
game's code as C that compiles back into the exact same game. DQIX Enhanced
is a port: it runs the game's own code on PC, with improvements on top.

**What we use from it:** its map of the game's code, the `symbols.txt` and
`relocs.txt` files in `config/usa/arm9`. They say where each of the main
processor's ~14,800 functions starts and ends, how it's encoded, and, for
every call, which part of the game's swappable code (its overlays) it goes
to. Our recompiler reads that map to cut the game into functions it can
turn into C. About 1,300 of those functions have names there, which makes
our research much faster. Without it, this project would have taken far
longer to get running.

**What the game you build doesn't use:** any of its decompiled C. Everything
in this repository, the recompiler, the runtime that stands in for the DS,
the renderers, multiplayer, the mods and the tools, is this project's own
(with parts translated from melonDS, see below). Its files are public
domain; we keep its notice in `config/LICENSE-dqix-decomp.txt`.

**What doesn't depend on it:** a copy of the map lives in this repository,
so nothing downloads anything from their project. The second processor's
code (ARM7) isn't in their map; our recompiler finds its functions itself.

We're also working on a decompilation of our own, with a different aim:
understanding the parts of the game the project's features need (characters
on the field, menus, the game's data), so they can be changed safely. Each
function we rewrite is checked against the game's own as you play, and
research mode's recordings are how we find out what the code does. Sessions
go to this project's relay, not to them. That decompilation builds on theirs
too: where they've already decompiled a function, we start from their C (and
their names for the game's structures), rewrite it our way, and check it
against the game; each such function says where it came from. Thank you
again. If you'd like to help decompile the game in the open, their project
welcomes contributors.

## About this project

The function names and boundaries come from the public-domain [Dragon Quest
IX decompilation project](https://github.com/DQIX/dqix-decomp) (see above).
The wireless chip, the 3D renderer and the sound follow the melonDS
emulator's research. How everything fits together, and
the tools for testing, are in [docs/TECHNICAL.md](docs/TECHNICAL.md).

Dragon Quest IX is © Square Enix / Level-5 / Armor Project / Bird Studio /
Koichi Sugiyama. This project isn't affiliated with or endorsed by Square
Enix or Nintendo. It contains no game files, and it only works with a ROM
you dumped from your own cartridge.

Licence: GPL-3.0-or-later (see `LICENSE`). It includes public-domain data
from the DQIX decompilation project (`config/`), libslirp (BSD,
`third_party/libslirp`), stb_truetype, stb_image and stb_vorbis (public
domain), dr_flac (public domain / MIT-0), and translated
parts of melonDS (GPL-3.0-or-later).
