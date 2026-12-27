/* what v1_duke3d_pad.c needs of the P4 launcher */
#pragma once
enum { PAPP_INPUT_START, PAPP_INPUT_A, PAPP_INPUT_B, PAPP_INPUT_MAX };
typedef struct { int values[PAPP_INPUT_MAX]; } papp_gamepad_state_t;
