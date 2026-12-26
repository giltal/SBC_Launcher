# Store: proposal

Written 2026-12-26, for the owner to decide. **Nothing here is built or published yet.** The Store belongs to Phase 5.
What the user gets: a Store tile, the P4's lists by category, one press to install, "Update" on what is older, and "Remove".

## Four decisions

| # | Question | Proposed | The other way |
|---|---|---|---|
| 1 | Where do the apps live? | A release named `apps` in `giltal/SBC_Launcher`: free, no server, works as on the P4 | The P4's own catalogue with a second file per app |
| 2 | Who signs the catalogue? | You, on your PC, with one command. The key never leaves it | GitHub signs after every merge |
| 3 | What is in it at first? | Our own and the P4's apps that have been *played* on the board. No community apps yet | Everything that builds (41 apps), community apps from the first day |
| 4 | snes9x and the Z80 code in Master System and Neo Geo: their licences forbid commercial use | Publish them for free, with the licence shown in the Store, as the P4 does; never on a board that is sold | Leave them out |

**1. Why not the P4's catalogue.** P4 launchers up to 0.41 read at most 64 KB of it, and it is 60,289 bytes today (downloaded size,
2026-12-26). A second file for each app would push it over, and those P4s would lose their Store. The format stays the same otherwise,
so the tools can be shared.

**2. Why by hand.** The P4 checks each app against a checksum in the catalogue, but nothing proves who wrote the catalogue: whoever gets
into the GitHub account can put a program on every board. With a signature they cannot, as long as the key is not on GitHub. The
price: a merged app is not in the Store until you run the command. That is also the moment to look at what is new.

**4.** This is my reading of the licence notes in the P4's README, not legal advice. For the GPL and AGPL apps, the
source they were built from must be public: the catalogue gets a link to it for every app, and an app without one is refused.

## The key

- Ed25519, in the format of `minisign` (in Buildroot already, 0.12, with libsodium).
- You make it once: `minisign -G`. It asks for a password. **Keep a copy of the key file and the password away from the PC.**
- Two public keys are built into the image: this one and a spare whose secret half stays offline. If the first is lost or stolen, the
  spare signs from then on, and the next image drops the first. Without a spare, every board would need a new image before it can
  install anything again.
- I never see the password or the secret key: you run that command yourself.

## The catalogue

`apps.json` as on the P4, plus `apps.json.minisig`. New or different:

| Field | For |
|---|---|
| `serial` | Goes up with every publish. The board remembers the highest it has seen (in `/data`) and refuses an older one, so nobody can bring back an old version with a known hole |
| `builds`: `{"arm64": {url, size, sha256}}` | One entry per processor in place of the single `url`. A board shows only what it can run |
| `needs`: `["gpu"]`, `["gl21"]` | Shown as "not for this board" instead of an app that ends at once |
| `abi` | The lowest launcher version. Otherwise: "update the launcher first" |
| `license`, `source` | For every app, not only for community apps |

## On the board

- `lx-store`, a program of its own like `lx-scan` and `lx-bt`, started when the Store opens and ended when it closes. It runs as the
  apps' user, so a hole in it cannot reach the system. lx-core only draws, and nothing of this can delay the start.
- It downloads with libcurl and mbedTLS (both in Buildroot). Order: catalogue, signature, serial, and only then is the file read at all. An
  app goes to a temporary file, is checked for size and SHA-256 and by the same rules as `papp_check.py`, and then takes the old one's place in one
  step. Power lost in between leaves the old app.
- The signature protects the way to the card. Once there, any app can change files on `/sd`: exFAT has no owners.
- HTTPS needs the right time, and the board starts without it. Time comes from the network first (`ntpd` is there); until then the
  Store says "waiting for the clock".
- `papp_ui_open_store("id")` works from then on: an app can send the user to another app's page.

## Steps

1. `sdk/tools/store.py`: collects built apps, checks them, writes `apps.json`, signs it. Tests with a throwaway key.
2. `lx-store` with a server on the PC. Tests: wrong signature, older serial, damaged file, wrong size, card full, network gone in the middle.
3. The screens in `ui.c`: list, one app, progress, update, remove. By pad alone.
4. On the board against the PC's server, then a trial release that only our test image looks at.
5. You make the key and publish. Community apps come after that, built from source by GitHub, so that what is reviewed is what is shipped.

Steps 1 to 4 need no key of yours and publish nothing.
