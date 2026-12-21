# Mods: texture packs and music packs

Both live in folders next to the game (`textures` and `music`) and are
turned on and off in the **Mods** menu. Nothing in the game's files is
changed: take the folder away and the game is as it was.

## Texture packs (Enhanced mode)

PNG pictures anywhere in the `textures` folder (outside `textures\dump`)
are drawn instead of the game's textures. Each is named after the texture
it replaces.

To make one:
1. Turn on **Mods > Dump textures** and play. Every texture shown is saved
   in `textures\dump`.
2. Redraw or upscale those PNGs. Keep their names and their see-through
   parts. A bigger picture than the original is fine.
3. Put them in `textures` (any subfolder except `dump`) and choose
   **Mods > Reload the texture packs**.

Hold **`** (the key left of 1) to see the game's own textures and compare.
**Upscale the 3D textures** enlarges the game's own textures 4x with xBR;
a pack's pictures come first.

## Music packs

Shared packs: *Mods > Music pack store* ([MUSIC-STORE.md](MUSIC-STORE.md)).

OGG (Vorbis), FLAC or WAV recordings in the `music` folder play instead of the
game's songs. Each is named after the song it replaces: `BG_012.ogg`,
`ME_003.flac`. A title after the name is fine (`BG_012 - Town.flac`), and
so is `BG_012.ogg.flac` (what renaming gives when Windows hides
extensions): the file's contents say whether it is OGG or FLAC.

- **Mods > Open the music folder** opens it and writes `songs.txt`, the
  list of every song (`BG_` songs, `ME_` jingles).
- **Mods > Show each song's name as it starts** puts the name in the
  window's title, so you can tell which one is playing.
- **Mods > Reload the music** after adding files: each takes over the next
  time its song starts.
- **Playing together:** a song is replaced only if every player has a
  recording of it (by its name), for everyone at once: each player's game must
  stay the same, and the pack changes the song in the game's memory. The
  others play as the game's own. (`runtime/music.c`, `DQIX_SESSION_SONGS`.)
- **Mods > Export the game's songs** writes every song as a WAV file to
  `music\export` (about 650 MB, a minute or two), made from the ROM's own
  sequences and instruments: close to the game's sound, not exact. Each
  file holds the intro and one pass of the loop, and `loops.txt` lists the
  loop points (as `LOOPSTART` / `LOOPLENGTH` in samples) to line a
  recording up with. A WAV with its loop (the "smpl" chunk, which sound
  editors and samplers keep) also works in the `music` folder, so an
  exported song can be edited and put back.

Looping: songs loop between the `LOOPSTART` and `LOOPSTART + LOOPLENGTH`
tags (or `LOOPEND`), in samples, the usual tags of game music rips.
Without them, songs loop the whole file and jingles play once.

The game's own song keeps playing silently (every note at volume 0), so
its timing, loops and anything the game waits for stay exactly the same;
the recording follows the game's fades, pauses and stops.
`music_pack_volume` in `settings.ini` (0 to 200, default 70) sets how loud
the recordings are next to the game's sound effects.

While playing together (Wireless), the game's own music plays: the
players' games must stay identical in memory, and a silenced song is a
change in memory. Replays of bug reports also leave music packs off.

Packs you share should contain only your own recordings or ones you have
the right to share.

## Transmog

A character can look as if they wore other equipment, while what they
really wear (and so every number: attack, defence, resistances) stays the
same. Turned on and off with **Mods > Transmog**.

Looks are chosen as **outfits**: **Mods > Outfits** keeps up to 10, like
the save slots keep saves. Each is a small text file of its own in
`mods/transmog` (next to the game): `outfit_01.txt` to `outfit_10.txt`, a
name and the 8 slots:

```
# DQIX transmog outfit (DQIX Enhanced: Mods > Outfits). Share this file as it is: ...
name      = Knight
head      = 12170   # Wonder helm
torso     = worn
arms      = worn
legs      = empty   # nothing
feet      = worn
weapon    = worn
shield    = worn
accessory = worn
```

A number that doesn't fit its slot (`head = 13621`, a torso piece) or isn't
an item of the game (checked against the item list read from your ROM) is
ignored: the slot shows what is really worn, and the game says which line it
was, on import and when an edited file is read again (the file is then
written again with that slot `worn`).

Every slot is listed, always in this order; after a number the game writes
the item's name (in your game's language) as a comment, which it doesn't
read. Outfit files of another layout (written by hand, or by an earlier
version) are read as well and written again this way when Mods > Outfits
opens.

Each slot: an item number, `worn` (what is really worn shows) or `empty`
(as if nothing were worn there: `head = empty`, no helmet, the hair shows);
a slot not listed is `worn`. Each slot takes its own kind of item: head
12xxx, torso 13xxx, arms 14xxx-15xxx, legs 16xxx, feet 17xxx, accessory
18xxx, weapon 19xxx-20xxx, shield 21xxx; a number of another kind is
ignored, since the game would make a broken model of it. **Mods > Item
numbers for transmog** writes and opens `transmog_items.txt` (also in
`mods/transmog`): every piece of equipment's number, by slot, with its name
in your game's language (read from your ROM).

To change one piece of equipment of one character (say, Riastea's hat):
**Mods > Outfits**, an empty outfit, **Make a new outfit** (everything in it
"as worn"), **Put it on a party member** > Riastea, **Change a piece** >
head > the hat, from the list of the game's items (by name, in your game's
language). She wears it at once; the rest is what she really wears.

Choose an outfit, then:
- **Make a new outfit** (an empty one): every slot as worn.
- **Put it on a party member**: party members 1-4, by name; they are
  dressed again at once (if Transmog is off, it offers to turn it on).
  **Take it off** (when someone wears it).
- **Change a piece**: a slot, then its look: *As worn*, *Nothing* or one of
  the game's items of that slot.
- **Copy a party member's looks into it**: what they look like now, with the
  looks chosen for them and, in the other slots, what they really wear
  (nothing worn: `empty`).
- **Name it**, **Empty this outfit** (taken off whoever wore it).
- **Edit its file** (in a text editor; saved changes show when you go back
  to the game: the files are read again whenever the window gets the focus).
- **Import an outfit file here**: any outfit file (`.txt`), e.g. one someone
  shared; a file that isn't one changes nothing.
- **Export it to a folder**: writes it there as `<name>.txt` (asks before
  replacing a file of that name), to share.

The list shows who wears each outfit; its last row takes a party member's
outfit off. `wearing.ini` (written by the game) keeps who wears which, by
name. **Mods > How transmog works** shows `mods/transmog/README.txt`, which
the game writes, inside the game a part at a time, or opens it in a text
editor.

Nothing in your save changes: turn Transmog off and everyone looks as they
are.

A player whose `transmog.ini` became outfits is told so once, in the game.

Before the outfits, the looks were chosen in `transmog.ini` next to the
game (a section per character, a line per slot). The first time a version
with outfits starts, it turns them into outfits: the characters with looks,
in the file's order, become outfits 1-10 (named after them; an outfit file
with the same looks already there is used again; past 10, the rest stay only
in the old file) and wear them, and `transmog.ini` is renamed
`transmog_old.ini` where it is (next to the game), with a note at its top
that it is deprecated. Nothing reads it anymore; it stays until you delete
it. (A `transmog.ini` in `mods/transmog`, from test builds, is used instead
if there is one.)

How it works and what it covers:
- The game keeps a cache of each party member's equipment and adds up their
  numbers from it, so the cache always holds what is really worn. When the
  game fills it, it is asked once more with the chosen looks, to learn their
  model numbers, and then fills it again with the real equipment. Only while
  the file name of one model part is made does the cache say the chosen look.
  A change of outfit (and turning Transmog on or off) makes the party's models again the
  way an equipment change does. A save made with and without transmog, also
  after outfits changed while playing, is identical byte for byte.
- It changes the party's 3D models: on the field, in battles and in the
  cutscenes played with those models. Menus (the equipment preview) and
  cinematics that draw characters their own way still show what is worn.
- A weapon look is used only on a weapon of the same kind (the same
  hundreds: 200xx swords, 203xx whips, 209xx bows, ...). In battle a weapon
  is held, drawn and swung the way its real kind is (a whip is only drawn
  when it strikes, a bow is held in the other hand), so another kind would
  not match the moves; such a look is left out and the real weapon shown.
- A slot where nothing is worn shows nothing: a shield look needs a shield
  (any) in hand, a helmet look something on the head.
- `empty` uses what the game itself shows for an empty slot (func_02072afc):
  nothing for the head, weapon, shield and accessory (without a helmet the
  hair shows), and the game's stand-ins for the body (what is under the
  armour; for the arms, the torso's sleeves). Their cache entries are learnt
  from the game. In battle, a whip's or bow's strike still shows the real
  weapon for a moment when the weapon slot is `empty` (the game names that
  model on its own and needs one).
- While playing together (Wireless) and in replays of bug reports, everyone
  looks as they are: the games must stay identical in memory.

## Recreate a character

*Mods > Recreate a character* opens an editing screen beside the game, which
keeps running behind it, so the character changes on screen a moment after
each change. Change any party member's body (man or woman), face, hairstyle,
hair colour, eye colour, skin, height and width, and rename them.

- Mouse: click a face or hairstyle number, a colour swatch, Man or Woman; the
  arrows step through the characters and the height and width.
- Keyboard or controller: up and down choose a row, left and right change it,
  Enter (A) on *Rename...* types a name. Esc (B) closes the screen.
- Faces and hairstyles 1-10 are the character creator's. The ones marked + are
  extras it doesn't offer: a man has one of each, a woman three (the extra
  hairstyles have their own colour). Only the ones that body can show are
  offered.
- Height and width go from 88% to 113% (a line marks 100%).
- *Done* keeps the changes; *Cancel* puts back the looks from when the screen
  was opened. Save in the game as usual to keep them: they are part of your
  adventure log.
- Only while walking around, never while playing together. Gear only one body
  can wear has to come off before changing the body.

How it works (`runtime/recreate.c`): the look is part of the character's
record in RAM (the same addresses in the USA and European games): the face and
hairstyle are items in the equipment list, a byte holds the body, skin and eye
colour, the next the hair colour, then the body's width and height. The model is
made again the way transmog does it. The ranges were found by trying each value
in the game; asa-o's DQIX save editor and Exaltys's preview sheets agreed.

## Modified ROMs (ROM hacks)

A ROM hack of Dragon Quest IX (USA or Europe) can be built like the game
itself: the recompiler translates the code it finds in the ROM, the hack's
own code included. Before that, the build checks the ROM against the symbol
map it was made with: every direct call into the main code has to land where
the map says. Another version of the game misses in almost all of them, and
is refused. A hack that rewrites a few calls for its own code (DQ9 mod v4:
12 of 64774) is allowed, up to 0.5% of them; the build then says so, and
`build/region/mismatches.txt` lists every call that differs.

Code that a hack adds to the ITCM in blocks of its own is put together with
the game's. Calls into the hack's code that the map would send elsewhere are
found by their address and compiled. A few, where it can't tell which
overlay is meant, are run in the interpreter when they are reached (the log
says "interpreting code at ...").

Enhanced's own features (widescreen, HD text, transmog...) hook particular
functions of the game. A hack that changes one of those may not work with
that feature.
