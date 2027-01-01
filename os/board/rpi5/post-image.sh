#!/bin/sh
# As on the Raspberry Pi 4, with the files of this folder.
BOARD_DIR=$(cd "$(dirname "$0")" && pwd) exec sh "$(dirname "$0")/../rpi4/post-image.sh" "$@"
