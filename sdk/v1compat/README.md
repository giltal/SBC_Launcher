# Apps of the P4 on this launcher

What `papp_build.py` adds to an app of the P4: `games.py` says which files. An app's own source stays as it is and is in the P4's repository.

The Store's Atari 800, Lynx and ZX Spectrum (versions 0.2.2, 0.2.1 and 0.2.1) are made of this folder and of

    https://github.com/giltal/ESP32_P4_Launcher/tree/17d0cf9fad13c6b740800446c7a2cd815472c775/apps/a800     Atari800, GPL-2.0-or-later
    https://github.com/giltal/ESP32_P4_Launcher/tree/17d0cf9fad13c6b740800446c7a2cd815472c775/apps/lynx     Handy, zlib licence
    https://github.com/giltal/ESP32_P4_Launcher/tree/17d0cf9fad13c6b740800446c7a2cd815472c775/apps/spectrum spectemu, GPL-2.0-or-later
    https://github.com/giltal/ESP32_P4_Launcher/tree/17d0cf9fad13c6b740800446c7a2cd815472c775/apps/common   what they share

with `python sdk/tools/papp_build.py <that folder>/build.py`.
