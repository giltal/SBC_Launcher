/* Quake's folders for saved games and settings: on the P4 the launcher makes them, and the game's own Sys_mkdir() does nothing. */
#include <sys/stat.h>
__attribute__((constructor)) static void folders(void)
{
	static const char *const d[] = { "/sd/saves", "/sd/saves/quake", "/sd/saves/quake/id1", "/sd/config", "/sd/config/quake", "/sd/config/quake/id1" };
	for (unsigned i = 0; i < sizeof d / sizeof *d; i++) mkdir(d[i], 0777);
}
