#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# screenshot.sh - Runs the taskmgr applet in Wine on a virtual X screen
# and saves a screenshot of each page.
#
# Usage: tests/screenshot.sh DIR OUT
#   DIR is a build directory, for example build/x86.
#   OUT is the directory for the PNG files.
#
# It needs Xvfb, ImageMagick (import) and Wine.

dir=${1:?usage: screenshot.sh DIR OUT}
out=${2:?usage: screenshot.sh DIR OUT}
wine=${WINE:-wine}
mkdir -p "$out"

Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
xvfb=$!
export DISPLAY=:99
sleep 2

failures=0
for page in processes performance startup users details services; do
    "$wine" "$dir/neobox.exe" taskmgr -page "$page" -selftest 0 >/dev/null 2>&1 &
    app=$!
    sleep 8
    import -window root "$out/taskmgr-$page.png" || failures=$((failures + 1))
    kill $app 2>/dev/null
    "${WINESERVER:-wineserver}" -k 2>/dev/null
    sleep 1
done

# The self test shows each page and must close with exit code 0.
if timeout 60 "$wine" "$dir/neobox.exe" taskmgr -selftest 8 >/dev/null 2>&1; then
    echo "PASS  taskmgr self test"
else
    echo "FAIL  taskmgr self test"
    failures=$((failures + 1))
fi

kill $xvfb 2>/dev/null
[ "$failures" -eq 0 ]
