/* Duke's menus know Space and Enter for "yes", which are B and nothing on a pad. In its menus A selects and B goes back, as in the
   launcher. A button keeps what it was when pressed until it is let go, so the A of "New game" does not fire the first shot. */
#include "duke3d.h"
#include "psram_app.h"
void v1_duke3d_pad(void *state)
{
	papp_gamepad_state_t *s = state;
	static int a_as, b_as;                          /* 0 up, 1 as itself, 2 as in a menu */
	int menu = ps[myconnectindex].gm & MODE_MENU, a = s->values[PAPP_INPUT_A], b = s->values[PAPP_INPUT_B];
	a_as = !a ? 0 : a_as ? a_as : menu ? 2 : 1;
	b_as = !b ? 0 : b_as ? b_as : menu ? 2 : 1;
	s->values[PAPP_INPUT_A] = a_as == 1;
	s->values[PAPP_INPUT_B] = b_as == 1 || a_as == 2;
	if (b_as == 2) s->values[PAPP_INPUT_START] = 1;
}
