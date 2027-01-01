#!/bin/sh
# As on the Raspberry Pi 4: the same radio chip, the same status LCD.
MODEL=5 exec sh "$(dirname "$0")/../rpi4/post-build.sh" "$@"
