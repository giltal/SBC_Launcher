# Start here

Clone with the P4 repositories beside it (on Windows: inside WSL2):

    git clone https://github.com/giltal/SBC_Launcher.git
    git clone https://github.com/giltal/ESP32_P4_Launcher.git
    git clone https://github.com/giltal/ESP32_P4_3D_Engine.git
    cd SBC_Launcher && claude

Then paste this prompt:

```
Read CLAUDE.md, docs/architecture.html, docs/WORKPLAN.md, docs/DECISIONS.md and docs/FACTS_ROCK2F.md
fully. Then read, in ../ESP32_P4_Launcher: CLAUDE.md, papp-sdk/include/papp/papp.h and
papp-sdk/runtime/papp_api.c. We are building the SBC Launcher described there.

The repository already holds the ABI headers, a Buildroot config, a loader prototype and host tests.
None of it has run on a board. Do Phase 0 only.

1. Run tests/host/run.sh and tell me if anything fails or is skipped.
2. Ask me the open questions in docs/DECISIONS.md and record my answers.
3. Spike S0: finish os/ (kernel config, U-Boot, partitions, dev variant; os/README.md lists what is
   missing), build the dev image in WSL2 and guide me through flashing it. I also have a stock Armbian
   vendor card as reference. Ask me for the board's address and login on each. Record from both: serial
   boot log with timestamps, kernel, U-Boot, dmesg for lima and rockchip-drm, Mesa version, free memory,
   and the plane list with formats and scaling limits.
4. On our Buildroot image, write spikes S1 to S5 as separate small programs in spikes/ and run each on
   the board. Put the exact command, the raw output and a one-line conclusion in docs/FACTS_ROCK2F.md.
5. Where I must look at the screen, tell me what correct looks like and wait.
6. Stop at the Phase 0 gate. Give me the results, what differs from the architecture document, and your
   recommendation for the GL 2.1 provider.
```

For later phases: "Do Phase 1 only. Stop at its gate."
