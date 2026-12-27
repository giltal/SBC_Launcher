#!/usr/bin/env python3
"""Makes a system update that boards install by themselves. docs/UPDATE.md tells the whole story.
  firmware.py make    OUT os/output/dev/images --board rock2f --text "What is new"      collects the files
  firmware.py sign    OUT --key store-key.pem                                           signs OUT/system.txt -> OUT/system.lxu
  firmware.py check   OUT [--public KEY]                                                looks at it as a board does
  firmware.py publish OUT [--yes]                                                       to the GitHub release; without --yes it only shows what it would do
The key is the one of the Store. sign and check --public need the package "cryptography"."""
import argparse
import base64
import getpass
import hashlib
import json
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import store  # noqa: E402

HEAD = b"lx-system-1 "
Error = store.StoreError


def digest(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest() if hasattr(hashlib, "file_digest") else hashlib.sha256(f.read()).hexdigest()


def words(body):
    return dict(line.split(" ", 1) for line in body.decode().splitlines() if " " in line)


def make(out, images, board, text):
    here = words(open(os.path.join(images, "system.txt"), "rb").read())
    text = " ".join(text.split())
    if not text or len(text.encode()) > 299:
        raise Error("the text must be 1 to 299 bytes long")
    if os.path.exists(out) and os.listdir(out):
        raise Error(f"{out} is not empty: give a new folder")
    os.makedirs(out, exist_ok=True)
    lines = [f"system {board}", f"serial {here['serial']}", f"version {here['version']}", f"text {text}"]
    for word, src, ext, limit in (("rootfs", "rootfs.squashfs", "squashfs", 512 << 20), ("kernel", "kernel.vfat", "vfat", 64 << 20)):
        path = os.path.join(images, src)
        size, sha = os.path.getsize(path), digest(path)
        if size > limit:
            raise Error(f"{src} is larger than its place on the card")
        name = f"{board}-{here['version']}-{sha[:8]}.{ext}"          # a file once published never changes
        shutil.copyfile(path, os.path.join(out, name))
        lines.append(f"{word} {name} {size} {sha}")
    with open(os.path.join(out, "system.txt"), "wb") as f:
        f.write(("\n".join(lines) + "\n").encode())
    return here["version"]


def sign(out, key, password):
    from cryptography.hazmat.primitives import serialization as s
    body = open(os.path.join(out, "system.txt"), "rb").read()
    try:
        k = s.load_pem_private_key(open(key, "rb").read(), password.encode())
    except ValueError:
        raise Error("the password is wrong, or this is not a key")
    with open(os.path.join(out, "system.lxu"), "wb") as f:
        f.write(HEAD + base64.b64encode(k.sign(body)) + b"\n" + body)
    return store.public(k)


def look(out, key=None):
    """-> (words, files)"""
    head, _, body = open(os.path.join(out, "system.lxu"), "rb").read().partition(b"\n")
    if not head.startswith(HEAD) or len(head) != len(HEAD) + 88:
        raise Error("not a signed update")
    if key:
        from cryptography.exceptions import InvalidSignature
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
        try:
            Ed25519PublicKey.from_public_bytes(base64.b64decode(key)).verify(base64.b64decode(head[len(HEAD):]), body)
        except InvalidSignature:
            raise Error("the signature is wrong")
    w = words(body)
    files = []
    for k in ("rootfs", "kernel"):
        name, size, sha = w[k].split()
        path = os.path.join(out, name)
        if os.path.getsize(path) != int(size) or digest(path) != sha:
            raise Error(f"{name} is not what the description says")
        files.append(name)
    return w, files


def notes(w):
    """For who finds the files on GitHub: what it is, and whose code"""
    return "\n".join([f"System for the board `{w['system']}`, version {w['version']}: {w['text']}", "",
                      "A board with this launcher installs it by itself: Settings, System update. It is a development system: a login at the board itself (keyboard, serial port, USB cable) has no password; over the network only with a key.", "",
                      f"The licences are those of its parts: Linux, U-Boot and BusyBox GPL-2.0, Mesa and LVGL MIT, glibc LGPL-2.1, and others. The firmware of the Wi-Fi chip is its maker's, as Radxa gives it out. All versions, patches and build scripts are in https://github.com/{store.REPO} (`os/`); `make legal-info` of Buildroot collects the sources."])


def publish(out, yes, run=subprocess.run):
    """The files first and the description last: at every moment a board finds what it names."""
    w, files = look(out)
    release, gh = f"system-{w['system']}", ["gh", "release"]
    there = run([*gh, "view", release, "-R", store.REPO, "--json", "assets"], capture_output=True, text=True)
    have = {x["name"] for x in json.loads(there.stdout)["assets"]} if there.returncode == 0 else set()
    new = [f for f in files if f not in have]
    print(f"{store.REPO}, release {release}: version {w['version']}; to add: {', '.join(new) or 'nothing'}")
    if not yes:
        print("nothing was sent: this needs --yes")
        return
    if there.returncode:
        if "not found" not in there.stderr:
            raise Error(there.stderr.strip())
        run([*gh, "create", release, "-R", store.REPO, "--prerelease", "--title", f"System for {w['system']}", "--notes", notes(w)], check=True)
    if new:
        run([*gh, "upload", release, "-R", store.REPO, *(os.path.join(out, f) for f in new)], check=True)
    run([*gh, "upload", release, "-R", store.REPO, "--clobber", os.path.join(out, "system.lxu")], check=True)
    run([*gh, "edit", release, "-R", store.REPO, "--notes", notes(w)], check=True)
    print("published")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    p = sub.add_parser("make"); p.add_argument("out"); p.add_argument("images"); p.add_argument("--board", required=True); p.add_argument("--text", required=True)
    p = sub.add_parser("sign"); p.add_argument("out"); p.add_argument("--key", required=True)
    p = sub.add_parser("check"); p.add_argument("out"); p.add_argument("--public")
    p = sub.add_parser("publish"); p.add_argument("out"); p.add_argument("--yes", action="store_true")
    a = ap.parse_args()
    try:
        if a.what == "make":
            print("version", make(a.out, a.images, a.board, a.text))
        elif a.what == "sign":
            print("signed with", sign(a.out, a.key, getpass.getpass("Password of the key: ")))
        elif a.what == "check":
            print("version", look(a.out, a.public)[0]["version"], "is right" + ("" if a.public else "; the signature was not checked (--public)"))
        else:
            publish(a.out, a.yes)
    except KeyboardInterrupt:
        sys.exit("firmware.py: stopped")
    except (Error, OSError, KeyError, subprocess.CalledProcessError) as e:
        sys.exit(f"firmware.py: {e}")


if __name__ == "__main__":
    main()
