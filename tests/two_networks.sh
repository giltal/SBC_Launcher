#!/bin/sh
# Cable and Wi-Fi in the same network, then only the cable is pulled out: the board must go on over Wi-Fi.
# In a network of its own (unshare -rn): needs no rights and touches nothing. The setting is taken from the board's script.
[ -n "$IN_NS" ] || IN_NS=1 exec unshare -rn sh "$0"
cd "$(dirname "$0")/.." || exit 1
ip link add cable type veth peer name far1; ip link add wifi type veth peer name far2
for i in cable wifi far1 far2; do ip link set $i up; done
ip addr add 10.9.0.2/24 dev wifi; ip addr add 10.9.0.1/24 dev cable
ip route add default via 10.9.0.254 dev wifi; ip route prepend default via 10.9.0.254 dev cable
way() { ip route get 1.1.1.1 | grep -o 'dev [a-z]*'; }
[ "$(way)" = "dev cable" ] || { echo "FAIL two networks: the cable is used while it is in"; exit 1; }
ip link set far1 down; sleep 0.2
[ "$(way)" = "dev cable" ] || { echo "FAIL two networks: this test shows nothing here"; exit 1; }
eval "$(grep '/ignore_routes_with_linkdown$' os/board/rock2f/overlay-dev/usr/bin/sbc-ethernet)"
[ "$(way)" = "dev wifi" ] && echo "PASS two networks: Wi-Fi goes on when the cable is pulled out" || { echo "FAIL two networks: Wi-Fi goes on when the cable is pulled out"; exit 1; }
