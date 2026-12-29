#!/bin/sh
# On the ROCK 2F, from /tmp: puts the changed cfg80211 and Wi-Fi driver in place of the board's, in memory only. A restart undoes everything.
# board.sh start          Wi-Fi off for the launcher, driver loaded again on the changed module
# board.sh <espnow_try arguments>   e.g. listen 20, say hello 5, ping 100 32, monitor 20
D=$(cd "$(dirname "$0")" && pwd)
[ "$1" = start ] || exec "$D/espnow_try" "$@"
way=$(ip route get "${SSH_CLIENT%% *}" 2>/dev/null)
case "$way" in *"dev wl"*|"") echo "You seem to be connected over Wi-Fi, which this switches off: use the network cable."; exit 1;; esac
[ "$(uname -r)" = 6.1.118 ] || { echo "another kernel than the module's"; exit 1; }
drv="modprobe aic8800_fdrv"; [ -f "$D/aic8800_fdrv.ko" ] && drv="insmod $D/aic8800_fdrv.ko espnow=1"     # our changed one, if it is there
killall wpa_cli wpa_supplicant 2>/dev/null; sleep 1
gone() { [ ! -d "/sys/module/$1" ] || rmmod "$1"; }
gone aic8800_fdrv && gone cfg80211 && insmod "$D/cfg80211.ko" && $drv || { dmesg | tail -n 15; echo "did not work: restart the board"; exit 1; }
i=0; while [ ! -d /sys/class/net/wlan0 ] && [ $i -lt 15 ]; do sleep 1; i=$((i + 1)); done
[ -d /sys/class/net/wlan0 ] || { dmesg | tail -n 15; echo "the Wi-Fi did not come back: restart the board"; exit 1; }
"$D/espnow_try" info
