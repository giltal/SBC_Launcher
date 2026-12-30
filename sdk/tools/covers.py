#!/usr/bin/env python3
"""Covers for the file picker, from pictures you have already. For each game it looks for a picture with the same name, else with the same
title, and copies it to <to>/<system>/<name of the game's file>.jpg. Put that folder on the card as "covers", beside "roms". Nothing is downloaded.

  covers.py --games H:/LauncherROMs --from H:/RetroArchROMs/_system/thumbnails [--from more] --to H:/LauncherROMs/covers [--dry-run] [--missing list.txt]

--from: a folder with a folder for each system, by our names (nes) or RetroArch-PI's (mastersystem). docs/COVERS.md"""
import argparse, os, re, shutil, sys
OTHER = {'a26': ['atari2600'], 'a78': ['atari7800'], 'a800': ['atari800'], 'arcade': ['mame', 'neogeo'], 'fba': ['neogeo', 'mame'], 'dc': ['dreamcast'], 'gen': ['genesis'], 'gg': ['gamegear'], 'sms': ['mastersystem'],
         'sgx': ['pcesupergrafx', 'pce'], 'pce': ['pcesupergrafx'], 'spectrum': ['zxspectrum'], 'gbc': ['gb'], 'gb': ['gbc'], 'col': ['coleco'], 'n64': ['n64']}
PICTURE = {'.jpg', '.jpeg', '.png'}; NO_GAME = {'.txt', '.sav', '.srm', '.state', '.xml', '.dat', '.nfo', '.jpg', '.png', '.ini', '.cfg'}
SETS = {'arcade', 'fba', 'neogeo'}                      # names of sets, not titles: only the same name counts

def tags(name): return {t.strip().lower() for g in re.findall(r'[(\[]([^)\]]*)[)\]]', name) for t in g.split(',')}
def title(name):
    n = re.sub(r'^\d+\.(?=\D)', '', re.sub(r'[(\[][^)\]]*[)\]]', ' ', name)).lower().replace('&', ' and ').replace('_', ' ')
    n = re.sub(r'^(.*?), (the|a)\b(.*)$', r'\2 \1\3', n.strip()); return re.sub(r'^the', '', re.sub(r'[^a-z0-9]', '', n))
def pictures(folders, system):
    """[(name, path)], the best folder first"""
    out = []
    for want in [system] + OTHER.get(system, []):
        for f in folders:
            for d in (os.listdir(f) if os.path.isdir(f) else []):
                if d.lower() == want and os.path.isdir(f'{f}/{d}'): out += [(os.path.splitext(n)[0], f'{f}/{d}/{n}') for n in sorted(os.listdir(f'{f}/{d}')) if os.path.splitext(n)[1].lower() in PICTURE]
    return out
def games(folder):
    """Names of the files without extension; not the tracks of a disc"""
    out = {}
    for at, _, files in os.walk(folder):
        cue = {os.path.splitext(f)[0].lower() for f in files if f.lower().endswith(('.cue', '.gdi', '.m3u'))}
        for f in files:
            n, x = os.path.splitext(f); x = x.lower()
            if f[0] == '.' or x in NO_GAME or n.lower().startswith('bios') or (x in ('.bin', '.raw', '.img') and cue and re.sub(r' \(track \d+\)$', '', n.lower()) in cue): continue
            out[n] = 1
    return sorted(out)
def match(names, pics, system):
    """{name: (path, 'name' or 'title')}"""
    same, by = {}, {}; out = {}
    for n, p in pics: same.setdefault(n.lower(), p); by.setdefault(title(n), []).append((n, p))
    for n in names:
        if n.lower() in same: out[n] = (same[n.lower()], 'name'); continue
        c = [] if system in SETS else by.get(title(n), []) if title(n) else []
        if c: out[n] = (max(c, key=lambda q: len(tags(q[0]) & tags(n)))[1], 'title')
    return out

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument('--games', required=True); ap.add_argument('--from', dest='src', action='append', required=True); ap.add_argument('--to', required=True); ap.add_argument('--dry-run', action='store_true'); ap.add_argument('--missing'); a = ap.parse_args()
    total = have = size = 0; missing = []
    for s in sorted(os.listdir(a.games)):
        if not os.path.isdir(f'{a.games}/{s}') or s in ('covers', 'bios'): continue
        g = games(f'{a.games}/{s}'); m = match(g, pictures(a.src, s), s)
        if not g: continue
        total += len(g); have += len(m); missing += [f'{s}/{n}' for n in g if n not in m]
        print(f'{s:10} {len(g):4} games, {len(m):4} covers ({sum(h == "title" for _, h in m.values())} by title)')
        for n, (p, _) in m.items():
            t = f'{a.to}/{s}/{n}{os.path.splitext(p)[1].lower()}'; size += os.path.getsize(p)
            if a.dry_run or (os.path.exists(t) and os.path.getsize(t) == os.path.getsize(p)): continue
            os.makedirs(os.path.dirname(t), exist_ok=True); shutil.copyfile(p, t)
    print(f'{have} of {total} games have a cover, {size / 1e6:.0f} MB' + (', nothing copied' if a.dry_run else ''))
    if a.missing: open(a.missing, 'w', encoding='utf-8').write('\n'.join(missing) + '\n')
if __name__ == '__main__': sys.exit(main())
