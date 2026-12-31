/* The board that counts as 100: Orange Pi Zero 3W (A733), 1 GB, system 2026.12.31-1414, measured 2026-12-31. Never changed within a main version.
 * Version 2 has another program for the interpreter: "cpu.fast.interp" and "cpu.all.interp" are missing here until the Zero 3W has run it, and count in no points until then. */
static const struct { const char *key; double v; } k_ref[] = {
	{ "cpu.fast.coremark", 14948.8 }, { "cpu.fast.nbody", 7.92923 }, { "cpu.fast.simd", 31.6993 },
	{ "cpu.all.coremark", 52887.8 }, { "cpu.all.nbody", 18.6852 }, { "cpu.all.simd", 139.826 },
	{ "mem.fast.read", 11.7616 }, { "mem.fast.write", 7.5426 }, { "mem.fast.copy", 4.95117 }, { "mem.all.copy", 4.47273 },
	{ "gpu.fill", 395.235 }, { "gpu.texture", 270.922 }, { "gpu.shader", 38.0019 }, { "gpu.triangles", 23.7927 },
	{ "gpu.calls", 135.296 }, { "gpu.upload", 205.245 }, { "gpu.scene.480", 175.258 }, { "gpu.scene.720", 106.628 },
};
