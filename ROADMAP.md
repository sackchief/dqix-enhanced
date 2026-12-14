# Roadmap

What's planned for DQIX Enhanced, roughly in order. Done items move to the
bottom with the version they arrived in.

## Next: v36.x, then v37

- [ ] **More for open rooms**: each room's ping in the list (the delay to
      its host), "online now" beside the counts, and a quick-match button
      (into a room near your story progress). Cost: the relay's free plan
      covers only a few hours of sessions a day, so busy open rooms need
      Cloudflare's paid plan (or most sessions on direct connections).
- [ ] **A first-launch choice**: "Like the DS" or "Enhanced (sharper 3D,
      Basic Widescreen)", asked once on a new install, so new players find
      what the project can do. Existing players keep their settings.
- [ ] **Steering the boat with the stick** in any direction, like walking.
- [ ] **Dynamic Widescreen polish**: the Zoom menu's smear (#16), a flicker
      after leaving the attribute points menu, the paler sky at the far
      sides in battles, and whatever play testing turns up.
- [ ] The window light in the Upover inn flickers (#19; not on a DS).
- [ ] **The turnstile in Gortress's prison**: drawn away from where it
      is (its shadow is right), with one arm stretched far across the
      floor. Also in Classic mode, so it's in the core, not widescreen;
      to be compared with a reference emulator.
- [ ] **The relay, for the paid Cloudflare plan** (no daily cap any more;
      the bill is by use, so fewer messages keep it near the $5 minimum):
      each message carries 2-3 frames of inputs instead of 1 (a third to a
      half of the requests); a new relay address that serves only DQIX
      Enhanced v34 and later (other builds get a "this relay has moved"
      message, and the deploy script to run their own); the old address
      kept for a few weeks for v33 players. The address is read from a file
      in the repository that updates come from (so a fork that updates from
      its own repository uses its own relay), the README says the relay is
      for DQIX Enhanced only, and the relay caps sessions per address and
      how long one can last.
- [ ] **Bug reports that still replay after an update**: the report keeps
      the build's widescreen settings that change what the game counts as
      in view, and the replay uses them.
- [ ] Letters cut short in the battle panels ("Lv '1"; one player, maybe
      the European version with HD text).

## Then

- [ ] **Direct connections between players** (v37): friends connect
      straight to each other where their networks allow (the MIT-licensed
      recomp-net approach, with credit), and the relay is only the fallback.
- [ ] **A reported bug with coups de grâce** (what goes wrong isn't known
      yet: no bug report). First a test-only switch that makes a coup de
      grâce available on the first turn of any battle (the game's own check
      forced to pass; never shown to players), with a save to start from,
      so it can be tested on demand. Then the fix, once we know what the
      bug is: a description, a photo or an F10 report from a player helps.
- [ ] **Cheats** (Mods > Cheats): Action Replay codes, then simple switches
      like double experience or gold. Off while playing with friends.

## Linux, Steam Deck and handhelds

The game already runs on Linux (every automated test is a Linux build);
what's missing is everything around it.

- [ ] **Installing on Linux**: rakmahefa's AppImage builder (v32) builds
      the game from your ROM; still to come: a desktop shortcut for the
      game and the updater without `.bat` files.
- [ ] **Steam Deck** (the v37 headline; in v34: "should work through the
      Linux AppImage, testers wanted"):
      - building with no compiler on SteamOS: BUILD.sh falls back to the
        AppImage's own toolchain (so RecompLauncher works on the Deck too);
      - a Deck preset on the first launch (its 1280x800 screen and Steam
        detected): fullscreen, **Dynamic Widescreen**, Auto resolution;
      - controls: default buttons that suit the Deck (the in-game menu on
        one), a recommended Steam Input layout to publish, and the Deck's
        touchscreen as the DS's touch screen;
      - typing (names, join codes) with Steam's on-screen keyboard;
      - Game Mode: leaving the game goes straight back to Steam, no window
        borders or dialogs;
      - updates from the game on Linux (needed for Linux in general).
      Tested on a real Deck at each step (a tester from the Discord).
- [ ] **Android**: the game built on a PC (phones can't run the build
      tools) and copied to the phone; the touchscreen as the DS's bottom
      screen; OpenGL ES versions of the shaders.
- [ ] **macOS**: Felix Bronnhuber's native Mac port, with a Mac tester.

## Multiplayer polish

- [ ] **Lag with four players** (reported after v32): find where the time
      goes (the relay's extra trips through the host, its 30 ms bundling at
      each end, the slowest player holding everyone back) and cut it.
- [ ] **The relay running out of its daily allowance**: on Cloudflare's free
      plan the relay hit its 100,000-request daily cap on 2026-10-30, and
      then nobody can join with a code until midnight UTC. Fewer messages
      (the host sending one bundle for all friends, not one per friend),
      direct connections first (hole punching, below), and the paid plan
      if it's still needed.
- [ ] **Lower input delay over long distances**: base it on the one-way trip,
      bundle less at the relay, and log every wait so lag can be traced.
- [ ] **The host window on Windows**: check the Copy button and the player
      list with 3-4 players.

## Modern options

Optional ways to play the DS never had, all off by default (Modern menu).

- [ ] **Widescreen, finishing touches**: in battles the sky picture is
      only as wide as the DS's screen, so the far sides show the game's
      paler backup sky. Pop-in at the sides while playing with friends.
- [x] **A free camera** (Presets > Free camera): turning all the way round
      everywhere (towns, dungeons, camera zones, the boat, the flying train),
      zoom (mouse wheel, right stick up/down, E / R), the back of one-sided
      polygons drawn; Presets > Camera at its usual distance everywhere. Tilt
      not yet.
- [ ] Check the analog stick in battles and every kind of menu.

## Multiplayer

The original game never had these, because its wireless only reached DSes in
the same room.

- [ ] **Join a session that has already started.**
- [ ] **Hole punching**: with a code, try a direct connection first and use
      the relay only when that fails (a little less delay).
- [ ] **Check NAT-PMP, PCP and IPv6 on real routers** (tested so far against
      a stand-in router only).
- [ ] **Lower input delay when the DSes aren't talking wirelessly**, so walking
      around during a session feels as responsive as playing alone.

## Content

- [ ] **Hand-written weekly DQVC news**: one message per sale, written by hand
      in Sellma's voice, replacing the single surviving message from April
      2010. The game turns the text into the news download.
- [ ] **Optional: the downloadable quests one per week**, in the order Nintendo
      released them, instead of all at once.
- [ ] **A new vocation: the Guardian** (ガーディアン), the advanced vocation
      from Dragon Quest X and Dragon Quest of the Stars, as a thirteenth
      vocation: its stats, skill tree, abilities, outfit and an unlock quest.
      After the game's vocation tables are understood, and with old saves
      still working (the save has room for twelve).

## Look and feel

- [ ] **HD-2D and ray-traced lighting** (Felix Bronnhuber): depth of field,
      bloom, colour grading, ray-traced shadows and occlusion, as Enhanced
      options with an effects window. Shadows that follow the time of day
      (the sun's angle from the game's clock) and moonlight at night.
- [ ] **An HD battle HUD**: our own panels from the game's numbers (names,
      levels, HP and MP bars) in the HD fonts.
- [ ] **Model packs**: more detailed models for items, monsters, people and
      the world (equipment last, it has the most combinations), following
      the game's own skeletons and animations; a model dump tool.
- [ ] **2D graphics packs and upscaling** (menus, the font, the HUD).
- [ ] **Recording**: a long press of the Share button saves the last 30
      seconds as a video.
- [ ] **Fine-tune the DS Lite screen filter** against photos of a real DS Lite
      running DQIX (colours per backlight level, pixel grid, motion blur).
- [ ] **Save states.**

## Reach

- [x] (In v32.) **The European version, with its five languages** (English, French,
      German, Italian, Spanish; players have asked for them): a map of the
      European game made with the decomp's `dsd` tool (only the USA and
      Japanese maps exist), the USA-specific fixes found in it (the leak
      patch, the anti-piracy functions, thread switching, the 3D queue, the
      stylus-arrow tags), European DQVC and download data, and a Language
      menu that sets the DS's language. Needs a European cartridge file to
      build and test with. European and USA players can't play together.
- [ ] **The Japanese version** (its map already exists in the decomp).

## Loose ends

- [ ] Find out why one test save never canvasses another in tag mode (every
      other pairing works; probably something in those two saves).
- [ ] Speed: 528 small jump stubs in the game's code still go through a
      slower path.

## Done

- [x] **v36.6**: snapshots, enemy info and the battle log, the battle overlay
      (mogelpeter's), the player's own usrcheat.dat, transmog outfit files;
      borderless fullscreen on Windows; Windows Defender's false alarm
      (Bearfoos) addressed; community fixes (#29, #33, #34, #35, #36, #39, #63,
      #67, #81, #84, #85, #86, #87, #88-#95, #96, #98).
- [x] **v36.5**: all cheats and codes and battle cheats (mogelpeter's, checked
      against the player's ROM, also while playing together); research mode
      (sessions sent to help the decompilation, opt-in; counted on the stats
      page); community fixes (#55, #73, #74, #76, #77, #78, #79, #80).
- [x] **v36.4**: save slots (up to ten adventures, each its own file: play,
      new adventure, copy, import into a slot, name, empty to save-backups);
      touch on Equip; the chat's send arrow; the player count over the last
      24 hours (the *daily players* badge).
- [x] **v36.3**: chat while playing together (the box at the bottom left:
      names, click to type, Quick messages, mute, folds into a tab with a
      new-message count; nothing saved); open rooms (host for anyone with a
      note, Browse open rooms, the word filter, remove a player, the save
      backed up first); the lobby's window closes when the session starts;
      the main menu's artwork with a save; Equip's layout only on Equip;
      controllers in lists and typing; paste (#61); experience x2-x8 (#70).
- [x] **v36.2**: Equip as a screen of its own in Dynamic Widescreen: its
      background beside it (`backdrops/equip.png`), the item's panel cut into
      its parts down the left (name, rarity, description, Used by, numbers);
      Find people to play with (the Discord, when hosting); the daily player
      count (the relay's `/count` and `/stats`).
- [x] **v36.1**: F12 screenshots of the whole window as you see it, at full
      size, as PNGs in a `screenshots` folder named by date and time (were
      the DS's two screens as BMPs, numbered from 0 at every launch); the
      update dialog's Discord line as a sentence, with a "Join the Discord"
      button.
- [x] **v36**: a modern opening in Dynamic Widescreen (the logos side by
      side on white, a big title screen, the main menu stacked with custom
      artwork for each time of day, character creation as its own screen
      with the keyboard and the last question big in the middle); a Cheats
      menu (Duwang2, #40; not yet: editing stats by number, changing
      vocation anywhere with the best gear, the spell and ability editor,
      every buff at once); transmog fixes (NelsonMai, #58); Help > Join the
      Discord; BUILD.sh in a folder with a space (NelsonMai, #68).
- [x] **v35.5**: an update always compiles the new version: the build no longer
      trusts file dates (an update could keep the old program and still say v35.3).
- [x] **v35.4**: SDL3.dll's own DLLs (libiconv-2.dll) ship with the game, so
      RecompLauncher starts it on every Windows PC (Flardarmar, #66).
- [x] **v35.3**: presets (and the one-time reset) undo a screen swap left on.
- [x] **v35.2**: the DS Lite screen filter off by default (new installs,
      the widescreen presets, settings reset by v35.1); Classic Mode keeps it.
- [x] **v35.1**: every player's screen settings start fresh in Dynamic
      Widescreen once, with a message pointing to Presets
      (settings_version in settings.ini: later versions change nothing).
- [x] **v35** (was to be v34.2): Presets instead of Modern (Basic and
      Dynamic Widescreen at 4x, Classic Mode with five layouts); Dynamic
      Widescreen by default for new installs; updates see the number after
      the dot; BUILD.sh fetches its own build tools on a Linux without them
      (the Steam Deck); the clouds' rims and stretching, white screens, the
      battle pointer, a party of one's experience window, black sides at the
      top of the Observatory. And: 4x 3D resolution by default; Dynamic Widescreen's opening
      (the title in the DS's order, the starry sky with black sides and its
      narration centred, the prologue's village widescreen, white flashes
      no longer jumping right); the relay serves only DQIX Enhanced v35
      and later (the game names itself; older builds and forks get a
      message; sessions of 12 hours at most).
- [x] **v34.1**: SDL3.dll next to the game for RecompLauncher ("failed
      loading SDL3 library"); DQIX Enhanced listed on RecompLauncher.
- [x] **v34 released as stable**: the in-game menu (` or the controller's
      Home button; nothing opens a window of its own), Linux as beta (also
      ARM64, https relay), macOS and the Steam Deck as experimental,
      RecompLauncher support, Transmog (Mods), fewer relay messages.
- [x] **v33 released as stable**: Dynamic Widescreen battles (submenus
      shown whole, the panels in the party's order, a party of one, long
      messages above the panels), dialogue boxes with a tag and Yes/No kept
      centred, the Krak Pot without the screen swap.
- [x] **v32 released as stable** (from v32-nightly1 to nightly3 and the
      fixes after): the European version and its Language menu
      (romusan495), a Linux AppImage builder (rakmahefa), HD text (Arthur
      Ferreira Soares), the Mods menu (texture packs on romusan495's work,
      xBR upscaling, music packs, song export), Dynamic Widescreen redone
      (windows move right, 4:3 menu screens, the battle panels bottom left),
      full-screen effects and movies in widescreen, the Alchemimicon's
      screens swapped, the inn's guests, Discord activity.
- [x] Installer that repairs old MSYS2s, ROMs in a zip, Controls fixed,
      fullscreen fixes, quitting asks first, the stick's walking, smooth
      outlines and shadows, black sides for DS-only places, Tab fast
      forward, saves in and out, self-attaching bug reports (v32-nightly1).
- [x] **v31 released as stable** (from v31-nightly1).
- [x] Basic widescreen (corners, sizes, opacity on the stick clicks),
      dynamic widescreen kept as experimental, single screen and the
      triggers, reset (Ctrl+R, Start+Select+L+R), volume, Controls remapping
      (v31-nightly1).
- [x] **v30 released as stable** (from v30-nightly1): widescreen without
      pop-in at the sides.
- [x] Widescreen: people, doors, items and monsters at the sides no longer
      vanish (the DS's box test answers for the wide view) (v30-nightly1).
- [x] **v29 released as stable** (from v29-nightly4): the sharper Enhanced
      mode and the new screen layouts.
- [x] Enhanced: up to 12x and Auto resolution, sharp bilinear upscaling;
      widescreen with the small screen in its own window; a Fullscreen bar
      on the second window (v29-nightly4).
- [x] Screens: swap them (F9), two windows for two monitors, widescreen
      battle commands in the top left corner, see-through small screen (O)
      (v29-nightly3).
- [x] Enhanced mode: the DS's rules for see-through effects, fog and soft
      outlines (clouds and Yggdrasil's glow) (v29-nightly1).
- [x] **v28 released as stable**: a real session across thousands of miles,
      both on apartment internet, through the relay (from v28-nightly2).
- [x] The updater: a real update to v27 and a rollback, tested on Windows.
- [x] Join with a code through a relay, on any internet (v28-nightly2).
- [x] **v27 released as stable** (from v27-nightly21).
- [x] A setup window (`Install Dragon Quest IX.bat`) with shortcuts and an
      uninstaller; NAT-PMP, PCP and IPv6 for multiplayer; Send a bug report (v27-nightly21).
- [x] The right stick turns the camera; double-click leaves fullscreen
      (v27-nightly18).
- [x] Widescreen: the world drawn wider, the top screen as a minimap; the
      stylus arrow hidden while walking with the stick (v27-nightly13).
- [x] The game's own icon for dqix.exe and its window, made from the ROM;
      dqix.exe starts the game when double-clicked (v27-nightly12).
- [x] Modern options: walk in any direction with the left stick; the top
      screen in the corner for widescreen monitors (v27-nightly11).
- [x] DQVC and the downloadable quests built into the game; no extra files
      needed (v27-nightly10).
- [x] In-game updates from GitHub, stable or nightly (v27-nightly9).
- [x] Every player gets their own daily DQVC stock; visitors can shop at the
      host's Sellma (v27-nightly8).
- [x] 3 and 4 players in co-op and tag mode (v27-nightly7, nightly8).
- [x] DQVC on the original calendar: sales start on Fridays at 08:00 UTC, new
      stock every day (v27-nightly6).
- [x] DQVC inside multiplayer sessions; the host window; the DS Lite photo as
      the default console (v27-nightly5).
- [x] Sessions stay in sync after a network hiccup; a session log for bug
      reports (v27-nightly4).
- [x] Playing with friends far away: tag mode and co-op over the internet
      (v27-nightly2, nightly3).
