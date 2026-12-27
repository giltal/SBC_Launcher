/* Descent and Descent II ask for a pilot's name, which a gamepad cannot type: suggest one. A is enough then; a keyboard replaces it. */
#pragma once
#include <string.h>
#ifdef BUILD_DESCENT2
#include "main_d2/newmenu.h"
#else
#include "main_d1/newmenu.h"
#endif
static int menu_with_name(const char *title, const char *sub, int n, newmenu_item *m, void (*f)(int, newmenu_item *, int *, int))
{
	if (n == 1 && m->type == NM_TYPE_INPUT && !m->text[0] && m->text_len >= 6) strcpy(m->text, "PLAYER");
	return newmenu_do(title, sub, n, m, f);
}
#define newmenu_do menu_with_name
