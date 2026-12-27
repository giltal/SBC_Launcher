#!/usr/bin/env python3
"""Makes the Store: a signed list of apps, and the files that go beside it. docs/STORE.md tells the whole story.
  store.py key   store-key.pem                          once: makes the key (asks for a password) and prints its public half
  store.py make  OUT app.papp ... [--apps store/apps.json] [--previous apps.lxs [--keep]]     collects and checks the apps
  store.py sign  OUT --key store-key.pem                signs OUT/list.txt -> OUT/apps.lxs
  store.py check OUT [--public KEY]                     looks at it as a board does
  store.py publish OUT [--yes]                          to the GitHub release; without --yes it only shows what it would do
--keep: the apps of the list before that are not given again stay as they are; their files must lie beside it.
An app is <folder>/<name>.papp with its icon.png beside it. Licence, source, category and text come from store/apps.json.
make, check and publish need Python alone; key and sign also the package "cryptography"."""
import argparse
import base64
import getpass
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import papp_check  # noqa: E402

HEAD, LIST_MAX, APPS_MAX, ICON_MAX = b"lx-store-1 ", 1 << 20, 500, 200_000
CATEGORIES = ("games", "emulators", "tools", "productivity", "education")
NAME = re.compile(r"[A-Za-z0-9_][A-Za-z0-9._-]*(?<!\.)")
REPO, RELEASE = "giltal/SBC_Launcher", "apps"


class StoreError(Exception):
    pass


def split(data):
    """A signed list -> (signature, what is signed)"""
    head, _, body = data.partition(b"\n")
    if not head.startswith(HEAD) or len(head) != len(HEAD) + 88:
        raise StoreError("not a signed list")
    return base64.b64decode(head[len(HEAD):]), body


def read_list(body):
    """-> (head values, {id: {word: value}})"""
    top, apps, now = {}, {}, None
    for line in body.decode().splitlines():
        word, _, value = line.partition(" ")
        if word == "app":
            now = apps[value] = {}
        elif word:
            (top if now is None else now)[word] = value
    return top, apps


def newer(a, b):
    n = [[int(x) for x in re.findall(r"\d+", v)] for v in (a, b)]
    return n[0] > n[1]


def unpack(previous, tmp, given):
    """The apps of a list made before, without the given ones, as files that make takes: with their folder's name and their picture"""
    here, (top, apps), files = os.path.dirname(os.path.abspath(previous)), read_list(split(open(previous, "rb").read())[1]), []
    look(here, listed=os.path.basename(previous))
    icons = open(os.path.join(here, top["icons"].split()[0]), "rb").read() if "icons" in top else b""
    for id_, a in apps.items():
        for arch in papp_check.ARCH.values() if id_ not in given else ():
            if arch in a:
                d = os.path.join(tmp, arch, a["dir"])
                os.makedirs(d)
                files.append(os.path.join(d, a["dir"] + ".papp"))
                with open(files[-1], "wb") as f:
                    f.write(open(os.path.join(here, a[arch].split()[0]), "rb").read())
                if "icon" in a:
                    at, n = map(int, a["icon"].split())
                    with open(os.path.join(d, "icon.png"), "wb") as f:
                        f.write(icons[at:at + n])
    return files


def app_id(f):
    try:
        return papp_check.check(open(f, "rb").read(), "any")[0]["id"]
    except papp_check.CheckError:
        return None                                  # make says what is wrong with it


def make_kept(out, files, info_file, previous, now=None):
    with tempfile.TemporaryDirectory() as tmp:
        return make(out, files + unpack(previous, tmp, {app_id(f) for f in files}), info_file, previous, now)


def make(out, files, info_file, previous=None, now=None):
    info = {k: v for k, v in json.load(open(info_file, encoding="utf-8")).items() if not k.startswith("_")}
    old_top, old = read_list(split(open(previous, "rb").read())[1]) if previous else ({}, {})
    apps, bad = {}, []
    for f in files:
        data = open(f, "rb").read()
        try:
            facts, err, _ = papp_check.check(data, "any")
        except papp_check.CheckError as e:
            facts, err = {"id": f}, [str(e)]
        i = info.get(facts["id"], {})
        for k in ("category", "text", "license", "source"):
            if not i.get(k):
                err.append(f"no {k} for {facts['id']} in {info_file}")
        if i.get("category") and i["category"] not in CATEGORIES:
            err.append(f"category {i['category']}: must be one of {', '.join(CATEGORIES)}")
        if i.get("source") and not i["source"].startswith("https://"):
            err.append("source must be an https address")
        limits = dict(text=239, license=59, source=199)
        err += [f"{k} is too long" for k, n in limits.items() if len(i.get(k, "").encode()) > n]
        name = os.path.basename(f)[:-5]
        if not err and (not NAME.fullmatch(name) or len(name) > 39 or not NAME.fullmatch(facts["id"])):
            err.append(f"cannot use the name {name} or the id {facts['id']}")
        home = re.search(rb"(/home/|/Users/|\\Users\\)[^/\\\0]+[/\\][^\0]*", data)
        if home:
            err.append(f"it holds a folder name of the PC it was built on: {home[0][:80].decode(errors='replace')}")
        if facts.get("hidden"):
            err.append("it is a developer app (PAPP_MF_HIDDEN): the home screen would not show it")
        if not err and not facts["version"]:
            err.append("no version: boards could not tell an update")
        if not err:
            a = apps.setdefault(facts["id"], dict(facts, dir=name, builds={}, icon=b"", info=i))
            if (a["version"], a["dir"], a["name"]) != (facts["version"], name, facts["name"]) or facts["arch"] in a["builds"]:
                err.append(f"two different files for {facts['id']}")
            a["builds"][facts["arch"]] = data
            icon = os.path.join(os.path.dirname(f), "icon.png")
            if os.path.exists(icon):
                a["icon"] = open(icon, "rb").read()
                if len(a["icon"]) > ICON_MAX or a["icon"][:8] != b"\x89PNG\r\n\x1a\n":
                    err.append("icon.png is not a PNG, or larger than 200 kB")
        bad += [f"{f}: {e}" for e in err]
    dirs = [a["dir"].lower() for a in apps.values()]
    bad += [f"two apps use the folder {d}" for d in sorted({d for d in dirs if dirs.count(d) > 1})]
    if not apps or len(apps) > APPS_MAX:
        bad.append(f"{len(apps)} apps: must be 1 to {APPS_MAX}")

    serial = int(now or time.time())                 # goes up by itself
    if serial <= int(old_top.get("serial", 0)):
        bad.append("this PC's clock is behind the list before: boards would refuse the new one")
    for id_, a in apps.items():                      # a board installs into this folder; another one would be a second copy
        was = old.get(id_, {})
        if was.get("dir", a["dir"]) != a["dir"]:
            bad.append(f"{id_}: its folder was {was['dir']}, now {a['dir']}: name the file as before")
        if "icon" in was and not a["icon"]:
            bad.append(f"{id_}: it had a picture; there is no icon.png beside the file")
    lines, packed, files_out = [f"serial {serial}"], b"", {}
    for id_, a in sorted(apps.items(), key=lambda x: (CATEGORIES.index(x[1]["info"]["category"]), x[1]["name"].lower())):
        lines += [f"app {id_}", f"dir {a['dir']}", f"name {a['name']}", f"version {a['version']}", f"category {a['info']['category']}",
                  f"license {a['info']['license']}", f"source {a['info']['source']}", "text " + " ".join(a["info"]["text"].split())]
        need = " ".join(f"{n}{v}" for n, v, f in a["imports"] if not f & 1)
        lines += [f"needs {need}"] if need else []
        if a["icon"]:
            lines.append(f"icon {len(packed)} {len(a['icon'])}")
            packed += a["icon"]
        for arch, data in sorted(a["builds"].items()):
            sha, was = hashlib.sha256(data).hexdigest(), old.get(id_, {}).get(arch, "").split()
            if was and was[2] != sha and not newer(a["version"], old[id_]["version"]):
                bad.append(f"{id_}: it has changed, but not its version ({a['version']}): boards would not see the update")
            # the checksum in the name: a file once published never changes, and old lists stay right
            name = f"{a['dir']}-{a['version']}-{arch}-{sha[:8]}.papp"
            if not NAME.fullmatch(name):
                bad.append(f"{id_}: version {a['version']} cannot be part of a file name")
            files_out[name] = data
            lines.append(f"{arch} {name} {len(data)} {sha}")
    if packed:
        sha = hashlib.sha256(packed).hexdigest()
        files_out[f"icons-{sha[:16]}.bin"] = packed
        lines.insert(1, f"icons icons-{sha[:16]}.bin {len(packed)} {sha}")
    body = ("\n".join(lines) + "\n").encode()
    if len(body) + 200 > LIST_MAX:
        bad.append("the list is larger than 1 MB")
    if bad:
        raise StoreError("\n".join(bad))
    if os.path.exists(out) and os.listdir(out):
        raise StoreError(f"{out} is not empty: give a new folder")
    os.makedirs(out, exist_ok=True)
    for name, data in {**files_out, "list.txt": body}.items():
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)
    gone = sorted(set(old) - set(apps))
    return dict(apps=len(apps), bare=sorted(k for k in apps if not apps[k]["icon"]), files=len(files_out), bytes=sum(map(len, files_out.values())), new=sorted(set(apps) - set(old)), gone=gone,
                updated=sorted(k for k in apps if k in old and apps[k]["version"] != old[k]["version"]))


def key_new(path, password):
    from cryptography.hazmat.primitives import serialization as s
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    if not password:
        raise StoreError("a key without a password is not made")
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    k = Ed25519PrivateKey.generate()
    pem = k.private_bytes(s.Encoding.PEM, s.PrivateFormat.PKCS8, s.BestAvailableEncryption(password.encode()))
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)       # never over an old one
    with os.fdopen(fd, "wb") as f:
        f.write(pem)
    with open(path + ".pub", "w") as f:                # not a secret: it goes into the image
        f.write(f"key {public(k)}\n")
    return public(k)


def public(k):
    from cryptography.hazmat.primitives import serialization as s
    return base64.b64encode(k.public_key().public_bytes(s.Encoding.Raw, s.PublicFormat.Raw)).decode()


def sign(out, key, password):
    from cryptography.hazmat.primitives import serialization as s
    body = open(os.path.join(out, "list.txt"), "rb").read()
    try:
        k = s.load_pem_private_key(open(key, "rb").read(), password.encode())
    except ValueError:
        raise StoreError("the password is wrong, or this is not a key")
    with open(os.path.join(out, "apps.lxs"), "wb") as f:
        f.write(HEAD + base64.b64encode(k.sign(body)) + b"\n" + body)
    return public(k)


def look(out, key=None, listed="apps.lxs"):
    """Everything the list promises is there -> (apps, files). With a public key: and it is signed with it."""
    sig, body = split(open(os.path.join(out, listed), "rb").read())
    if key:
        from cryptography.exceptions import InvalidSignature
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
        try:
            Ed25519PublicKey.from_public_bytes(base64.b64decode(key)).verify(sig, body)
        except InvalidSignature:
            raise StoreError("the signature is wrong")
    top, apps = read_list(body)
    want = [top["icons"]] if "icons" in top else []
    want += [a[arch] for a in apps.values() for arch in papp_check.ARCH.values() if arch in a]
    for line in want:
        name, size, sha = line.split()
        data = open(os.path.join(out, name), "rb").read()
        if len(data) != int(size) or hashlib.sha256(data).hexdigest() != sha:
            raise StoreError(f"{name} is not what the list says")
    return apps, [line.split()[0] for line in want]


def notes(apps):
    """For who finds the files on GitHub: whose code it is, and where"""
    return "\n".join(["Files of the Store in the launcher. They are for small ARM Linux boards with this launcher, not for the ESP32-P4.", "",
                      "| App | Version | Licence | Source |", "|---|---|---|---|",
                      *(f"| {a['name']} | {a['version']} | {a['license']} | {a['source']} |" for a in apps.values()), "",
                      f"Built with the SDK in https://github.com/{REPO} (`sdk/`)."])


def publish(out, yes, run=subprocess.run):
    """The apps first and the list last: at every moment a board finds what its list names. Old files stay for boards with an old list."""
    apps, files = look(out)
    gh = ["gh", "release"]
    there = run([*gh, "view", RELEASE, "-R", REPO, "--json", "assets"], capture_output=True, text=True)
    have = {x["name"] for x in json.loads(there.stdout)["assets"]} if there.returncode == 0 else set()
    new = [f for f in files if f not in have]
    print(f"{REPO}, release {RELEASE}: {len(apps)} apps; {len(new)} files to add, {len(files) - len(new)} are there already")
    if len(have | set(files)) + 1 > 1000:
        raise StoreError("GitHub allows 1000 files in one release: delete old ones first")
    for f in new:
        print("  +", f)
    if not yes:
        print("nothing was sent: this needs --yes")
        return
    if there.returncode:
        if "not found" not in there.stderr:
            raise StoreError(there.stderr.strip())
        run([*gh, "create", RELEASE, "-R", REPO, "--prerelease", "--title", "Apps", "--notes", "Files of the Store in the launcher."], check=True)
    if new:
        run([*gh, "upload", RELEASE, "-R", REPO, *(os.path.join(out, f) for f in new)], check=True)
    run([*gh, "upload", RELEASE, "-R", REPO, "--clobber", os.path.join(out, "apps.lxs")], check=True)
    run([*gh, "edit", RELEASE, "-R", REPO, "--notes", notes(apps)], check=True)
    print("published")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    p = sub.add_parser("key"); p.add_argument("file")
    p = sub.add_parser("make"); p.add_argument("out"); p.add_argument("files", nargs="+"); p.add_argument("--previous"); p.add_argument("--keep", action="store_true")
    p.add_argument("--apps", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "store", "apps.json"))
    p = sub.add_parser("sign"); p.add_argument("out"); p.add_argument("--key", required=True)
    p = sub.add_parser("check"); p.add_argument("out"); p.add_argument("--public")
    p = sub.add_parser("publish"); p.add_argument("out"); p.add_argument("--yes", action="store_true")
    a = ap.parse_args()
    try:
        if a.what == "key":
            w = getpass.getpass("New password for the key: ")
            if w != getpass.getpass("The same again: "):
                raise StoreError("they were not the same")
            print("key", key_new(a.file, w))
            print(f"This line goes into store/store.conf; it is also in {a.file}.pub. Keep copies of {a.file} and the password away from this PC, and never on GitHub.")
        elif a.what == "make":
            if a.keep and not a.previous:
                raise StoreError("--keep needs --previous")
            r = (make_kept if a.keep else make)(a.out, a.files, a.apps, a.previous)
            print(f"{r['apps']} apps, {r['files']} files, {r['bytes'] / 1e6:.1f} MB. New: {', '.join(r['new']) or '-'}. "
                  f"Updated: {', '.join(r['updated']) or '-'}. No longer there: {', '.join(r['gone']) or '-'}. Without a picture: {', '.join(r['bare']) or '-'}")
        elif a.what == "sign":
            print("signed with", sign(a.out, a.key, getpass.getpass("Password of the key: ")))
        elif a.what == "check":
            print(f"{len(look(a.out, a.public)[0])} apps, all files are right" + ("" if a.public else "; the signature was not checked (--public)"))
        else:
            publish(a.out, a.yes)
    except KeyboardInterrupt:
        sys.exit("store.py: stopped, nothing was made")
    except (StoreError, OSError, subprocess.CalledProcessError) as e:
        sys.exit(f"store.py: {e}")


if __name__ == "__main__":
    main()
