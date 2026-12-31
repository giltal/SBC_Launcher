# The Store

Built 2026-12-26. The owner made the key and the spare on 2026-12-26; their public halves are in `store/store.conf`.
**Open since 2026-12-26** with Doom, Calculator, Clock and Files: https://github.com/giltal/SBC_Launcher/releases/tag/apps
The list of the last time, for `--previous`, is always there: `gh release download apps -R giltal/SBC_Launcher -p apps.lxs`.

## Where things are

One release on GitHub, `apps` in `giltal/SBC_Launcher`, holds everything. There is no server of ours.

| File in the release | What it is |
|---|---|
| `apps.lxs` | the signed list of all apps |
| `doom-1.2.0-arm64-1a2b3c4d.papp` | one app; version, processor and the start of its checksum are in the name, so a published file never changes |
| `icons-<checksum>.bin` | all icons in one file |

A board gets the list and the icons when the Store is opened, and an app when somebody presses Install. Moving to another host means copying the
files and changing one line, `url`: the list names its files without an address (a full `https://` address is allowed too).

### GitHub's limits (its documentation, read 2026-12-26)

| Limit | For us |
|---|---|
| each file below 2 GiB, 1000 files per release | about 1000 versions of apps; then old ones are deleted, or a second release takes over |
| no limit stated for the size of a release or for downloads | |
| usage far above that of others may be slowed down or suspended (acceptable use policies, section 9) | a risk only with very many users |
| files in the repository itself: blocked above 100 MiB, repository best below 1 GB | apps go into the release, never into the repository |
| API without a login: 60 requests an hour for each address | not used: the files have fixed addresses |

### Other places

| | Free | Then | Against it |
|---|---|---|---|
| Cloudflare R2 | 10 GB, downloads free | about 0.0185 USD per GB and month | an account and a domain of our own: its free address is not meant for real use |
| Backblaze B2 | 10 GB, downloads up to 3 times what is stored | 6.95 USD per TB and month, 0.01 USD per GB downloaded | account; the free downloads are few for a small Store |
| GitLab packages | no figure found for packages | | another account for the same thing |
| Codeberg | 1.5 GiB without asking | on request | free licences only (not the SNES core), and no projects written mostly with AI tools |

GitHub is the choice. R2 is the way out if downloads ever become a problem.

## The list

First line: `lx-store-1 `, then the Ed25519 signature of everything after that line, in base64. Then text, one word and its value on each line:

    serial 1798300000
    icons icons-0123456789abcdef.bin 40211 <sha256>
    app game.doom
    dir doom
    name Doom
    version 1.2.0
    category games
    license GPL-2.0-or-later
    source https://...
    text The classic shooter ...
    needs SYS1 DISP1
    icon 0 9120
    arm64 doom-1.2.0-arm64-1a2b3c4d.papp 612345 <sha256>

- `serial` is the time it was made. A board keeps the highest it has seen and refuses a lower one, so nobody can bring back an old version with a known hole.
- One line for each processor. A board shows only what it can run.
- `needs`: the interfaces the app requires; an older launcher shows "Needs a newer launcher". An unknown word is passed over.
- Text and not JSON, unlike the P4: a few lines of C read it. The signature is checked before any of it is read.

## On the board

`lx-store` (`core/lxstore.c`) runs only while the Store is on the screen or something is being installed, as the apps' user. lx-core
draws, and reads neither the network nor a PNG. An app is downloaded to `apps/.store`, checked for size, SHA-256, processor, id and version, and then put in its
place in one step; a new one appears as a whole directory. An update takes the old file's place wherever the user has moved it, and
leaves other files there alone. Stopped, damaged, cut off or no room: the old app stays.

What it does not protect from: once on the card, any app can change files there (exFAT has no owners). And an app is native code: the
limits of `lx-run` contain accidents, not attacks. So look at what you sign.

`/data/store.conf` takes the place of `/usr/share/lx/store.conf`, for tests: `url`, `key` (up to four), `offers`, `ca`. Only with an `http://` url is the
list fetched without TLS.

## The owner's part

Once, on your own PC (needs Python and its package `cryptography`):

    python sdk/tools/store.py key store-key.pem
    python sdk/tools/store.py key store-key-spare.pem

Each asks for a password and prints a line `key ...` (also in `<file>.pub`): both go into `store/store.conf`, then into a new image. Keep the key files and passwords away from this
repository, with a copy that is not on the PC. The spare never needs to be there: if the first key is lost or stolen, the spare signs, and the next image drops the
first. Without a spare, no board could install anything until it has a new image.

Every time:

    python sdk/tools/store.py make out doom/doom.papp ... --previous <last time's folder>/apps.lxs --keep
    python sdk/tools/store.py sign out --key store-key.pem
    python sdk/tools/store.py check out --public <key>
    python sdk/tools/store.py publish out                 shows what it would send
    python sdk/tools/store.py publish out --yes           sends it, with gh: the apps first, the list last

`make` takes only apps that `papp_check.py` passes and that have a line in `store/apps.json` with licence and source. It refuses a changed app with the old version,
and one whose folder or picture is not as before. With `--keep` only new and changed apps are given; the others are taken over from the folder of the list before.
An app that is left out of the list leaves the Store; it stays on the boards that have it.

## Which apps

Decided: only apps that were played on a board, and no community apps at first. `store/apps.json` has Doom, Calculator, Clock and Files, and since
2026-12-27 the 11 games of the e3d engine, Quake, OpenTyrian, Duke Nukem 3D and Descent. No game data is in the Store: the texts say which file is needed.

- **Duke Nukem 3D** and **Descent** may be given away only free of charge (BUILD licence, Parallax licence). In this Store they are; they must not be on a board
  or a card that is sold. Their licences are inside the apps.
- **Descent II** was played with its free demo; same licence as Descent, so the same rule. In the Store since 2026-12-27 (list 1798386824).

- **Space Karting HD**, **Dustline HD** and **Gorgewing HD**: in the Store since 2026-12-28 (list 1798415175, signed by the owner); Space Karting HD 1.1.0 since 2026-12-29 (list 1798574094). List 1798396209 (`build/store-out-hd`) was signed but never published: its apps had
  no pictures and other folder names. `make` refuses such a list now.
- **Emulators**: twelve with a free licence (GPL) since 2026-12-29 (list 1798575949). Nine more the same day (list 1798577677):
  Atari 800, Lynx and Spectrum (free licences), and SNES, Genesis, Master System, Game Gear, MAME and FB Alpha, which may be given away but not sold:
  **if boards or the launcher are ever sold, these six have to leave the Store first.**
  The setup of a new board offers what the Store has, by category.

Dreamcast, PSP (1.3.0), Atari 800 (0.2.2), Lynx and Spectrum (0.2.1): since 2026-12-30 (list 1798591609).

**Prepared, not published:** list 1798751503 in `build/store-out-hd4`, on top of that one: Space Karting HD 1.2.0, Dustline HD 1.1.0, Gorgewing HD 1.1.0 (a choice of resolution), Skyrift HD 1.0.0 and Board Benchmark 1.0.1. It takes the place of `build/store-out-bench`.
CoreMark's name may be used only with its unchanged program; its licence is inside the app.

Open:

- **Neo Geo** (the P4's gngeo): GPL with a Z80 part that forbids commercial use; the two do not go together, whoever publishes it. FB Alpha plays Neo Geo.
- **ColecoVision, Neo Geo Pocket, Game & Watch** (the P4's): licences not looked up.
- The P4's sources were built with this repository's SDK: it must be public before a GPL app is published.
