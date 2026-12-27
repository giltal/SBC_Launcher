/* OpenTyrian: opentyr.h says "typedef long JE_longint" for the 4 bytes a number has in its files. Here a long has 8. */
#pragma once
#define JE_longint JE_longint_of_the_p4
#include "opentyr.h"
#undef JE_longint
typedef int JE_longint;
