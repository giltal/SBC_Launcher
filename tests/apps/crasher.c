/* crasher: says something, then breaks: what the home screen tells about it */
#include "papp/papp.h"
PAPP_MANIFEST(.id = "test.crasher", .name = "Crasher", .version = PAPP_APP_VERSION);
int main(int argc, char **argv)
{
	(void)argc; (void)argv;
	for (int i = 1; i <= 30; i++) papp_log("line %d before the end\n", i);
	*(volatile int *)16 = 1;
	return 0;
}
