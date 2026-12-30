/* One pad, stick or wheel: from the kernel's event codes to the standard pad of the app interface.
 * No devices in here, so tests/host/pad_test.c can check it without one. */
#pragma once
#include "papp_abi.h"
#include <linux/input.h>
#include <stdbool.h>

enum { PAD_ROLES = PAPP_AXIS_LT, PAD_MAP_BITS = 20 };
typedef struct {                             /* a line of gamepads.txt */
	uint8_t btn[PAD_MAP_BITS];           /* button bit -> button bit, 0xFF = ignored */
	int8_t  kind;                        /* PAPP_PAD_*, -1 = not said */
	int8_t  spring;                      /* wheels, spring=: how strong its motor may be, percent; -1 = not said */
	uint16_t range;                      /* wheels, range=: degrees from lock to lock; 0 = not said */
	uint8_t naxis;
	struct { uint8_t role, to; bool inv; } axis[8];
} padmap_t;
typedef struct {
	/* what the device has: filled in before pad_setup() */
	uint8_t key[KEY_CNT / 8 + 1], abs[ABS_CNT / 8 + 1];
	struct input_absinfo info[ABS_CNT];
	char    name[80], driver[32];
	/* pad_setup() */
	bool    by_name, xbox_names;         /* the driver names its buttons / calls the left one BTN_X */
	uint8_t kind, nbuttons;
	padmap_t map;
	/* state */
	uint32_t b;                          /* by_name: PAPP_BTN_*, else bit n = button n + 1 */
	int16_t  axis[PAD_ROLES];
	int8_t   hx, hy;
} pad_t;

bool pad_is_pad(const pad_t *p);             /* worth being a player at all */
/* Whose pad becomes player 1's now that nobody is, or -1: the only one there is. *ms: how long to wait before that. A pad that has
 * played in the app that runs may be a second player's: the first one's gets PAD_BACK_MS to come back. gone: ms since it went */
enum { PAD_BACK_MS = 5000 };
int  pad_first(const bool *here, const bool *played, int n, bool app, int64_t gone, int *ms);
void pad_setup(pad_t *p);
void pad_event(pad_t *p, int type, int code, int value);
void pad_view(const pad_t *p, papp_gamepad_t *g, papp_joystick_t *j);    /* buttons of g not mapped yet */
uint32_t pad_mapped(const pad_t *p, uint32_t buttons);
void padmap_clear(padmap_t *m);
/* The text of gamepads_mine.txt with this model's line set to btn, or taken out (NULL). old: what it is now; shared: gamepads.txt, whose
 * other settings for the model (kind, axes, picture) come along. Returns the length, 0 = out is too small */
size_t padmap_save(const char *old, const char *shared, uint16_t vid, uint16_t pid, const char *name, const uint8_t *btn, char *out, size_t cap);
/* The same for a wheel's range= and spring=; everything else of its line stays. shared as above */
size_t padmap_wheel(const char *old, const char *shared, uint16_t vid, uint16_t pid, const char *name, int range, int spring, char *out, size_t cap);
/* The user's own line may be from before a pad's 15th button was read: it is taken from the shared line, if no other button does its work */
void padmap_late(padmap_t *own, const padmap_t *shared);
bool padmap_line(const char *line, uint16_t vid, uint16_t pid, padmap_t *m);
/* What a wheel's motor should do: what the app asked for, scaled by the user's strength, as on the P4 */
typedef struct { int range, spring, force; } wheel_t;   /* range 0, spring -1 = the user's */
wheel_t pad_wheel(const padmap_t *m, wheel_t app, int shake);
static inline bool bit_get(const uint8_t *b, int i) { return b[i >> 3] >> (i & 7) & 1; }

uint8_t  key_usage(int code);                /* evdev key -> HID usage, 0 = none */
uint16_t key_text(uint8_t usage, uint16_t mods);
