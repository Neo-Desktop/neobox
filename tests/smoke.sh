#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# smoke.sh - Runs the neobox applets in Wine and checks the results.
#
# Usage: tests/smoke.sh DIR
#   DIR is a build directory, for example build/x86. It must contain
#   neobox.exe and the springboards.
#
# A "required" test must pass. An "info" test shows its output only,
# because Wine does not implement all of the functions that it needs
# (for example event logs, ICMP and account lookups).

dir=${1:?usage: smoke.sh DIR}
wine=${WINE:-wine}
failures=0

# run_required NAME PATTERN COMMAND...
#   Runs COMMAND. The test passes if the exit code is 0 and the output
#   contains PATTERN.
run_required() {
    name=$1 pattern=$2
    shift 2
    out=$("$wine" "$@" 2>&1)
    rc=$?
    if [ $rc -eq 0 ] && printf '%s' "$out" | grep -q -- "$pattern"; then
        echo "PASS  $name"
    else
        echo "FAIL  $name (exit code $rc)"
        printf '%s\n' "$out" | sed 's/^/      /'
        failures=$((failures + 1))
    fi
}

# run_info NAME COMMAND...
#   Runs COMMAND and shows its exit code and the start of its output.
run_info() {
    name=$1
    shift
    out=$("$wine" "$@" 2>&1)
    rc=$?
    echo "INFO  $name (exit code $rc)"
    printf '%s\n' "$out" | head -n 12 | sed 's/^/      /'
}

nb="$dir/neobox.exe"

run_required "list"            "ps"                    "$nb" list
run_required "ver"             "Version"               "$nb" ver
run_required "uptime"          "up "                   "$nb" uptime
run_required "ps"              "Process information"   "$nb" ps
run_required "ps -m"           "Priv Pk"               "$nb" ps -m
run_required "ps -d"           "Thread detail"         "$nb" ps -d
run_required "ps -t"           "Process tree"          "$nb" ps -t
run_required "ps -x"           "Cswtch"                "$nb" ps -x
run_required "info"            "Kernel version"        "$nb" info
run_required "info -d"         "Volume"                "$nb" info -d
run_required "info -s"         "Installed software"    "$nb" info -s
run_required "service query"   "SERVICE_NAME"          "$nb" service query
run_required "service config"  "BINARY_PATH_NAME"      "$nb" service config
run_required "springboard ver" "Version"               "$dir/ver.exe"
run_required "springboard ps"  "Process tree"          "$dir/ps.exe" -t

# TCP_PORT names a port on 127.0.0.1 with a listener (CI starts one).
if [ -n "$TCP_PORT" ]; then
    run_required "ping tcp"    "Received = 2"          "$nb" ping -n 2 -i 0 "127.0.0.1:$TCP_PORT"
fi

# An unknown applet must fail.
if "$wine" "$nb" no-such-applet >/dev/null 2>&1; then
    echo "FAIL  unknown applet (exit code 0)"
    failures=$((failures + 1))
else
    echo "PASS  unknown applet"
fi

run_info "getsid"              "$nb" getsid
run_info "loggedon"            "$nb" loggedon -l
run_info "loglist"             "$nb" loglist -n 3 Application
run_info "ping icmp"           "$nb" ping -n 2 -i 0 127.0.0.1
run_info "ping tcp closed"     "$nb" ping -n 2 -i 0 127.0.0.1:9
run_info "suspend unknown"     "$nb" suspend no-such-process
run_info "kill unknown"        "$nb" kill no-such-process

echo "$failures required test(s) failed."
[ "$failures" -eq 0 ]
