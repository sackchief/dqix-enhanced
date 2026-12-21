# The music pack store

*Mods > Music pack store* lists music packs that players share. Choosing one downloads it from its
creator's own link, puts its recordings in `music/packs/<pack name>/`, and plays them at once.
*Mods > Use a music pack* switches between the packs you have and your own recordings (the
`music` folder). Music packs themselves: [MODS.md](MODS.md#music-packs).

The project hosts no music. Each pack stays on its creator's storage; the list
(`mods/music-catalog.txt` in this repository) only has links, and a pack is listed when the
project accepts it.

## Browsing

The store is one page: the packs on the left, a card on the right about the one selected (who made
it, its size, how many songs, a line about it, and whether you have it: *Not downloaded*,
*Downloaded* or *In use*). Choose a pack to download it (it's used as soon as it's in), to switch
to it, or to go back to your own recordings. The game keeps going while a pack downloads; choose the
store again to see how far it is or to stop it.

## Sharing your pack (from the game)

The store's first row, *Share a pack of your own...*, does it step by step:

1. **Choose the recordings**: your `music` folder (or a pack you already have).
   Only share recordings you made yourself, or that you have permission to share.
2. **Name it**: the pack's name, the name to credit, and one line about it.
3. **The game makes the zip** in `music/share/` while you keep playing (a message says when it's
   ready).
4. **Upload it to Google Drive**: the game opens the `music/share` folder and Google Drive in your
   browser. Drag the zip into Drive. Then right-click it > *Share* > *Share*, set *General access*
   to *Anyone with the link*, and press *Copy link*.
5. **Paste the link** in the game (Ctrl+V). The game checks that the link gives the zip to anyone
   (not a sign-in page) and tells you what to fix if it doesn't.
6. **Send it**: GitHub's *Share a music pack* form opens with everything filled in. Sign in (a free
   account), tick the two boxes and press *Create*. When the project accepts it, it shows in
   everyone's store.

No GitHub account? The pack's details are copied when the form opens: paste them on the players'
Discord instead. Keep the zip on your Drive: the store downloads it from there.

### By hand

1. **Make the zip.** Recordings named after the songs they replace, as in the `music` folder:
   `BG_012.ogg`, `ME_003 - Fanfare.flac` (OGG, FLAC or WAV). They can sit in a folder inside the
   zip. Anything else in it (notes, pictures) is left out when the game installs it.
2. **Put it online** where a link downloads it:
   - Google Drive: upload the zip, *Share*, *General access: Anyone with the link*, copy the link.
     (A link only you can open gives the game a sign-in page instead: it says so.)
   - Dropbox: a share link (the game asks Dropbox for the file itself).
   - GitHub: a release's file link, or any other https address of the zip.
3. **Ask for it to be listed:** open an issue with the *Share a music pack* form (name, your name,
   a line about it, the link, its size and how many songs).

## Listing a pack (for the maintainers)

Check that the link downloads the zip (not a sign-in page), that it has `BG_` / `ME_` recordings,
and that it sounds right in the game; then add a block to `mods/music-catalog.txt` and close the
issue. The game reads the list from the main branch, so it shows as soon as it's pushed. To take a
pack off (its creator asks, the link is dead, or a rights holder objects), delete its block.

## How it works

`runtime/modstore.c`: the list from
`raw.githubusercontent.com/sackchief/dqix-enhanced/main/mods/music-catalog.txt`; the download on
a thread of its own (`runtime/download.c`: WinHTTP on Windows, a socket and OpenSSL elsewhere,
following redirects; Google Drive and Dropbox share links are turned into direct ones); the zip
opened by `runtime/unzip.c` (stored or deflated entries; only `BG_` / `ME_` .ogg, .flac and .wav,
without their folders), into a hidden folder first and renamed when everything went well. The pack
chosen is `music_pack_in_use` in `settings.ini`. Sharing: `modstore_share_start` writes the zip
(entries stored as they are: the recordings are compressed already) and `modstore_check_link`
downloads only a link's first bytes to see that it's a zip; the form is GitHub's issue form with its
fields in the address (`?template=music-pack.yml&name=...`). Tests: `tests/music_store/test.sh`
(`DQIX_MUSIC_CATALOG=url` points the game at another list).
