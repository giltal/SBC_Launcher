"""What papp_build.py changes for a v1 game of the P4, besides its papp_syscalls.c (see v1_linux.c).
name: (extra sources here, {source file: extra compiler flags})"""
GAMES = {
    "doom": (["v1_doom.c"], {"papp_i_sound.c": ["-Dopl_synth_player=v1_doom_player"],
                             "d_client.c": ["-DI_GetTime=v1_doom_time"]}),
}
