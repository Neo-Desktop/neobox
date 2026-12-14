#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# screenshot.sh - Runs the taskmgr applet in Wine on a virtual X screen
# and saves a screenshot of each page. If the build has the window mode
# (-gui), it also saves screenshots of some applets in their windows.
#
# Usage: tests/screenshot.sh DIR OUT
#   DIR is a build directory, for example build/x86.
#   OUT is the directory for the PNG files.
#
# It needs ImageMagick (import) and Wine. If DISPLAY is not set, it
# starts Xvfb. The GoogleTest program neobox_applet_tests.exe runs the
# task manager self test.

dir=${1:?usage: screenshot.sh DIR OUT}
out=${2:?usage: screenshot.sh DIR OUT}
wine=${WINE:-wine}
mkdir -p "$out"

xvfb=
if [ -z "$DISPLAY" ]; then
    Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
    xvfb=$!
    export DISPLAY=:99
    sleep 2
fi

failures=0
# "performance-N" selects card N of the Performance page: 2 and later
# are the disks and the network adapters.
for shot in processes performance performance-2 performance-3 apphistory startup users details \
    services; do
    page=${shot%%-*}
    resource=0
    [ "$page" != "$shot" ] && resource=${shot#*-}
    "$wine" "$dir/neobox.exe" taskmgr -page "$page" -resource "$resource" -selftest 0 \
        >/dev/null 2>&1 &
    app=$!
    sleep 8
    import -window root "$out/taskmgr-$shot.png" || failures=$((failures + 1))
    kill $app 2>/dev/null
    "${WINESERVER:-wineserver}" -k 2>/dev/null
    sleep 1
done

# The window mode: a list view (autoruns, uninstall) and a text view
# (ps). The build has the window mode if the self test does not give the
# "no window mode" error.
if ! "$wine" "$dir/neobox.exe" hex2dec --gui-selftest 1 2>&1 | grep -q "no window mode"; then
    for app in autoruns uninstall ps; do
        "$wine" "$dir/neobox.exe" "$app" --gui-run >/dev/null 2>&1 &
        pid=$!
        sleep 10
        import -window root "$out/gui-$app.png" || failures=$((failures + 1))
        kill $pid 2>/dev/null
        "${WINESERVER:-wineserver}" -k 2>/dev/null
        sleep 1
    done
fi

[ -n "$xvfb" ] && kill $xvfb 2>/dev/null
[ "$failures" -eq 0 ]
