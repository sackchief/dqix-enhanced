**The newest work, less tested.** Use the stable release for your main
adventure; try this one in its own folder with a copy of your save.

**New in v36.4-nightly1** (since stable v36.3)

- **The touch screen works on Equip again** (Dynamic Widescreen): with the
  item's details laid out at the left, clicks on the Equip screen did
  nothing; now they touch it as usual.
- **The chat's Quick button is now a send arrow**: type, then press Enter
  or the arrow. (The quick messages are gone.)

**New in v36.3-nightly4**

- **The main menu's artwork, evenly bright with a save**: the artwork
  beside the touch screen was darker than beside the top screen.
- **Equip's layout only on Equip**: Battle Records' pages (the Quest List,
  Accolades, the Item List, the Wardrobe...) and "The story so far..."
  share its parchment, and got cut into Equip's pieces. Thanks to the
  players on the Discord for the screenshots.
- **Paste in Join a friend** (#61): Ctrl+V (or Shift+Insert) pastes the
  host's code into the game's own text boxes, and the on-screen keyboard
  has a Paste key.
- **Cheats: experience from battles x2, x3, x4 or x8** (#70): Cheats >
  Party > Experience from battles. The battle's message still shows the
  usual amount; your characters get the extra.
- **The chat starts folded** into its tab: open it when you want it.

**New in v36.3-nightly3**

- **The main menu's artwork with a saved adventure** (Dynamic Widescreen):
  with an adventure log, the touch screen shows the Adventure Log window,
  which hid the picture's match at the screen's edges, so the menu stayed
  side by side without its artwork. Now the menu is recognised by the top
  screen alone when it fits exactly.

**New in v36.3-nightly2**

- **Lists and typing work with a controller again**: choosing a save to
  import (or export), the room list, the on-screen keyboard (a note for an
  open room, a chat message): the D-pad, the stick and the buttons did
  nothing there (only the keyboard and the mouse worked). DS A (the right
  face button) chooses, DS B goes back.

**New in v36.3-nightly1** (since stable v36.2): chat and open rooms, for
testing before v36.3.

- **Chat while playing together**: a chat box at the bottom left, in the
  lobby and in the game, with everyone's names in their own colours.
  - Click the line at the bottom to type: the keyboard types into the chat
    instead of the game, Enter sends, Esc stops. Ctrl+V pastes.
  - *Quick* sends a short message ("Ready!", "Wait for me!", "Thanks!",
    "Heading to a grotto"...).
  - The arrow at the top folds it into a small tab, which shows how many
    messages are new and glows until you open it again.
  - Click someone's name to mute them (click again to hear them).
  - With a controller: *Wireless > Play with friends far away > Chat:
    write a message* (with the on-screen keyboard), *a quick message*, or
    *fold away / show*.
  - Messages are never saved, and never in bug reports or screenshots.
- **Open rooms: play with anyone**: when you host, choose *Open to anyone*
  and write a short note ("grotto farming", "story, chapter 5", "new
  players welcome"). Your room is listed in *Wireless > Play with friends
  far away > Browse open rooms* until the session starts, for everyone on
  the same version.
  - In open rooms the chat hides rude words, and the host can remove a
    player (*Remove a player*).
  - Your save is copied to the `backups` folder before you play with
    people you don't know.
  - Hosting for friends works as before, with a code.
- **The lobby's window now closes when the session starts** (it could stay
  over the game, on friends' screens especially).

**To test it together**, everyone needs v36.3-nightly1 (open rooms only
list rooms on your own version). Please send F10 bug reports from each
player if something goes wrong.

**New in v36-nightly13**

- **A Cheats menu** (the USA version; thanks to Duwang2, #40):
  - Party: infinite HP and MP in battles, a full heal in a battle, and
    every stat kept at 999.
  - Battle: who strikes first, coup de grâce always ready, tension always
    at 100, critical hits every time, the full combo bonus on every attack,
    buffs and debuffs that last the whole battle, monsters that can't run
    away, platinum king jewels or gem slimes in every monster battle (boss
    battles stay as they are), and the enemies' HP and MP in the window's
    title bar.
  - Money and items: max gold, gold in the bank and mini medals, and 99 of
    every item you already have.
  Your choices are kept in `cheats.ini`. Cheats are off while playing
  together. Cheats change your adventure, so try them on a copy of your
  save.
- **Transmog fixes** (thanks to NelsonMai, #58): a face-covering helmet
  as a look (the Dragon warrior helm, the masks) now hides the face as the
  real one does (before, the eyes and mouth showed through it); and a head
  look on a character without a helmet no longer stays in the game's item
  cache (the hair could take the hat's shape, and the game's numbers could
  count it).
- **Help > Join the Discord**: opens the players' Discord server in your
  browser. The invite is also in Help > About, in the bug report's steps,
  and in the update messages (with an "Open the Discord" button: what's
  new in each version is posted there).
- **BUILD.sh from a folder with a space in its path** (thanks to NelsonMai,
  #68): RecompLauncher installs into "Recomp Library"; on the Steam Deck
  and any Linux that needs BUILD.sh's own build tools, they now go into
  `~/.local/share/dqix-enhanced/build-tools` there, so the build no longer
  stops with "Error 127".

**New in v36-nightly12**

- **Character creation as a screen of its own** (Dynamic Widescreen): the
  little touch screen in the corner is taken apart around your hero:
  - the steps' numbers and the step's name in the top left, without the
    parchment;
  - the step's own choices (gender, body type, hairstyle, hair colour,
    face, skin colour, eye colour) under them, bigger;
  - the button hints along the bottom left;
  - the name: the keyboard big in the middle, see-through, with the name
    above it;
  - "Begin your adventure with this character?": big in the middle, with
    Yes / No, so you can look your hero over before you answer;
  - after Yes: nothing of it, the hero's flight on its own.
  Everything still works by touch (mouse) where it is shown.
- The opening logos' sides cost less to draw (for slower graphics chips).

**New in v36-nightly11**

- **The title screen big from its first frame**: right after the logos,
  "Begin your adventure" showed small for a split second before growing.
  The title's layout is now ready in the black between them.

**New in v36-nightly10**

- **The companies' logos at the start, side by side** (Dynamic
  Widescreen): the two screens the same size next to each other, like a
  modern game's logos, and the rest of the window in the colour of the
  screens' edges: white with the logos, fading in and out with them. Also
  when they play again after the title screen.

**New in v36-nightly9**

- **No more flashes going from the main menu to character creation**:
  the menu's art no longer stays over character creation while it fades
  in, and character creation takes its own layout from its first frame
  (before, the usual layout, then a stretched picture showed for a frame
  or two each).
- **The menu's art no longer shows up on other screens**: after naming
  your character, the white fade could be taken for the night menu for a
  moment (the bottom screen flashed). The art now needs both screens to
  match, except right after the title screen or during the menu itself.

**New in v36-nightly8**

- **The main menu's stacked layout and art come straight after the title
  screen**: no more few frames of the usual layout in between, and the
  menu is recognised from the first frames of its fade in.

**New in v36-nightly7**

- **Character creation fills the window in Dynamic Widescreen**: the
  blue background continues to the left of the screen, under the small
  screen, instead of black (custom artwork: `backdrops/chargen.png`). It joins
  the game's picture the same way as the main menu's art, and fades in
  and out with it frame by frame.
- **The main menu's art beside the bottom screen** now also follows the
  fades exactly (the bottom screen's picture is drawn as 3D there, which
  the game fades separately).

**New in v36-nightly6**

- **The art fades exactly with the menu**: measured frame by frame, the
  art beside each screen is now as bright as that screen's own edge
  throughout the fades in and out (before, the top half went darker than
  the top screen while fading: the game's fade was counted twice).

**New in v36-nightly5**

- **No seam between the main menu and the art beside it**: the art was
  reshaped so the tower, sky and clouds continue exactly where the
  screens end; its colours run into each screen's own edge, row by row;
  and right next to the screens it is drawn in DS-sized pixels like the
  game's picture, becoming smooth further out. The screens themselves
  stay sharp (nightly4's blur over their sides is gone).

**New in v36-nightly4**

- **Character creation and the other screens before an adventure keep the
  usual Dynamic Widescreen layout**: only the main menu itself is stacked
  with the art (nightly2 and 3 stacked everything from the title screen
  until an adventure began).
- **Pressing START on the title screen** no longer jumps to another layout
  for a moment before the menu.

**New in v36-nightly3**

- **The main menu's art follows the time of day**: the menu's picture
  changes each time the game comes back to it (day, sunset, night), and
  the art beside it now has a version for each, with stars at night.
- **The art fades exactly with the menu**, frame by frame, in and out,
  instead of trailing behind it.
- **The title screen after the menu waits too long** (the game shows its
  opening again): the big title layout comes back as the first time,
  instead of both screens stacked.

**New in v36-nightly2**

- **The main menu, stacked and framed by custom artwork in Dynamic Widescreen**:
  after the title screen, the two screens sit stacked in the middle of the
  window (as on the DS) and painted sky, clouds and the rest of the tower
  fill the window beside them, continuing the menu's own picture. The art
  fades with the game's own fades and only shows while the menu's picture
  is there (creating your character, for example, has black sides as
  before). The artwork is `backdrops/menu.png` in the game's folder.

**New in v36-nightly1** (since stable v35.5)

- **A bigger title screen in Dynamic Widescreen**: the title screen's
  movie used to sit small in the window, with a mostly black bottom
  screen taking the rest. Now the movie fills as much of the window as it
  can, and of the bottom screen only "Begin your adventure" and START
  show, right under it (clicking START works as before). Once you press
  START, the usual layout is back. The other presets are unchanged.
