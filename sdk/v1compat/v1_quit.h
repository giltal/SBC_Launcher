/* v1_quit.h - Atari 800, Lynx and ZX Spectrum end when the launcher asks. On the P4 only their own menu ends them; here they were killed after 3 s, and
 * the Lynx writes a cartridge's saves only at its end. Each reads the pad once a picture: that also looks for the request, and sets the program's own
 * flag (V1_QUIT), as its menu does. Included before the program by games.py. Tested by tests/v1_quit.py and tests/board. */
#pragma once
#include "papp/papp.h"
#include "odroid_input.h"
#define odroid_input_gamepad_read(s) (odroid_input_gamepad_read(s), (void)(papp_exit_requested() ? (V1_QUIT = true) : false))
