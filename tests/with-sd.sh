#!/bin/sh
# with-sd.sh <folder> <command...>: runs the command with <folder> as /sd, on a system that has no /sd of its own.
# Needs root, or: unshare -rm tests/with-sd.sh ... (then nothing of it is left afterwards)
set -eu
SD=$(cd "$1" && pwd); shift; R=${SDROOT:-/tmp/sdroot}; mkdir -p "$R"
if ! [ -d "$R/sd" ]; then
  mount -t tmpfs none "$R"; mkdir "$R/sd"
  for d in /*; do n=${d#/}
    case $n in sd|init|lost+found) continue;; esac
    if [ -L "$d" ]; then ln -s "$(readlink "$d")" "$R/$n"
    elif [ -d "$d" ]; then mkdir "$R/$n"; mount -o rbind "$d" "$R/$n"; fi
  done
  mount -o bind "$SD" "$R/sd"
fi
if [ "$(awk '{ print $3; exit }' /proc/self/uid_map)" = 1 ]; then      # not the real root: back to an ordinary user
  cd "$R"; pivot_root . .; umount -l .; cd /
  exec unshare --map-user=1000 --map-group=1000 "$@"
fi
exec chroot "$R" "$@"
