# The music pack store

*Mods > Music pack store* lists music packs that players share. Choosing one downloads it from its
creator's own link, puts its recordings in `music/packs/<pack name>/`, and plays them at once.
*Mods > Use a music pack* switches between the packs you have and your own recordings (the
`music` folder). Music packs themselves: [MODS.md](MODS.md#music-packs).

The project hosts no music. Each pack stays on its creator's storage; the list
(`mods/music-catalog.txt` in this repository) only has links, and a pack is listed when the
project accepts it.

## Sharing your pack

1. **Make the zip.** Recordings named after the songs they replace, as in the `music` folder:
   `BG_012.ogg`, `ME_003 - Fanfare.flac` (OGG, FLAC or WAV). They can sit in a folder inside the
   zip. Anything else in it (notes, pictures) is left out when the game installs it.
2. **Put it online** where a link downloads it:
   - Google Drive: upload the zip, *Share*, *General access: Anyone with the link*, copy the link.
     (A link only you can open gives the game a sign-in page instead: it says so.)
   - Dropbox: a share link (the game asks Dropbox for the file itself).
   - GitHub: a release's file link, or any other https address of the zip.
3. **Ask for it to be listed:** open an issue with the *Share a music pack* form (name, your name,
   a line about it, the link, its size and how many songs). Only share recordings you made or have
   permission to share.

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
chosen is `music_pack_in_use` in `settings.ini`. Tests: `tests/music_store/test.sh`
(`DQIX_MUSIC_CATALOG=url` points the game at another list).
