#!/bin/bash
# On-demand ARM entry point for one session. Reuse an already loaded MGL.
set -eu
cd /media/fat/darkforces
case "${1:-}" in
    hdmi) name="Dark Forces HDMI" ;;
    crt) name="Dark Forces CRT" ;;
    *) exit 2 ;;
esac
mode=$1
shift
exec 9>/tmp/darkforces-session.lock
flock -n 9 || { echo "Dark Forces session already active"; exit 1; }
if pidof darkforces-mister >/dev/null; then echo "Dark Forces already running"; exit 1; fi
mgl="/media/fat/darkforces/core/$mode.mgl"
test -s "$mgl" || { echo "Missing $mgl"; exit 1; }
for f in core/PinedraDF.rbf "$mode.sh" darkforces-mister; do
    test -s "$f" || { echo "Missing /media/fat/darkforces/$f"; exit 1; }
done

./"$mode.sh" --validate-data

load_core() {
    timeout 5 sh -c 'echo "load_core $1" > /dev/MiSTer_cmd' sh "$1"
}
active() {
    [ "$(cat /tmp/CORENAME 2>/dev/null)" = "$name" ] &&
        [ "$(cat /tmp/RBFNAME 2>/dev/null)" = "Pinedra SDK" ]
}
echo "Starting $name"
if ! active; then
    load_core "$mgl"
    for ((i=0;i<150;i++)); do
        active && break
        sleep .1
    done
fi
active || { echo "Timed out waiting for $name"; exit 1; }

# Let the previous GL process exit if the user switched directly from a game.
for ((i=0;i<50;i++)); do
    grep -qs 'libGL.so' /proc/[0-9]*/maps || break
    sleep .1
done
active || exit 0
if grep -qs 'libGL.so' /proc/[0-9]*/maps; then echo "GPU still busy"; exit 1; fi
export PND_GONE_NOTE="/tmp/darkforces-core-gone.$$"
trap 'rm -f "$PND_GONE_NOTE"' EXIT
status=0
./"$mode.sh" "$@" 9>&- || status=$?
echo "$name exited with status $status"
if [ "$status" != 75 ] && [ ! -e "$PND_GONE_NOTE" ] && active; then
    load_core /media/fat/menu.rbf
fi
exit "$status"
