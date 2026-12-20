#!/bin/sh
# Bring your YACardEmu cards (the arcade's 3DX+ card files) into a Super3DX+ save: tools/cardimport.py (a window; with arguments, the console)
cd "$(dirname "$0")" || exit 1
exec python3 tools/cardimport.py "$@"
