#!/usr/bin/env python3
"""os/fresh.py <output folder> [fix]: old copies of a rebuilt package's files, in the folders of the packages that use it.

Buildroot gives each package a folder with copies of what it needs, and puts the system together from all of them. A package that
is built again (a new patch in os/patches, say) changes only its own folder: the old copies of the others then go into the image.
Exit code 1: there are some. With fix they are replaced, and the system has to be put together again."""
import os, stat, sys

def look(out, fix=False):
    pp, build, owner, bad = out + '/per-package', out + '/build', {}, []
    for d in sorted(os.listdir(build)):
        try: lines = open(f'{build}/{d}/.files-list.txt', encoding='utf-8', errors='replace').read().splitlines()
        except OSError: continue
        for l in lines:
            name, _, f = l.partition(','); owner.setdefault(os.path.normpath(f), set()).add(name)
    seen = {}                                              # file: {package: (size, time)}
    for name in sorted(os.listdir(pp)):
        for top, _, files in os.walk(f'{pp}/{name}/target'):
            for n in files:
                s = os.lstat(top + '/' + n)
                if stat.S_ISREG(s.st_mode): seen.setdefault(os.path.relpath(top + '/' + n, f'{pp}/{name}/target'), {})[name] = (s.st_size, int(s.st_mtime))
    for f, has in seen.items():
        names = owner.get(f, set())
        if len(set(has.values())) < 2 or len(names) > 1: continue          # two packages bring it: Buildroot's order decides
        # Whose it is; the list is empty for a package that was installed a second time: then the newest
        name = next(iter(names)) if names and next(iter(names)) in has else max(has, key=lambda n: (has[n][1], n))
        for other in has:
            if has[other] == has[name]: continue
            bad.append((name, f, other))
            if fix: os.unlink(f'{pp}/{other}/target/{f}'); os.link(f'{pp}/{name}/target/{f}', f'{pp}/{other}/target/{f}')
    return bad

if __name__ == '__main__':
    bad = look(sys.argv[1], 'fix' in sys.argv[2:])
    for name, f in sorted({(n, f) for n, f, _ in bad}): print(f'old copies of {name}: {f} in', ', '.join(sorted(o for n, g, o in bad if (n, g) == (name, f))))
    sys.exit(bool(bad))
