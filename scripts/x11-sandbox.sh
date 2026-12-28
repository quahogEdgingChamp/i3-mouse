#!/bin/sh
# Runs a command inside a private X11 desktop: Xvfb with i3 (and its bar),
# optionally picom and a tray, all on a D-Bus session of their own. i3-mouse
# grabs the keyboard, moves the pointer and adds a tray icon, so this is how
# to test it without touching the real desktop.
#
#   scripts/x11-sandbox.sh [-d :N] [-s WxH] [-c] [-t] [-k] -- command [args...]
#     -d :N   the display (default :90; never :0)
#     -s WxH  screen size (default 1600x1000)
#     -c      run picom, so ARGB windows are see-through
#     -t      run snixembed, which shows StatusNotifierItem icons in i3bar
#     -k      keep the desktop running after the command ends, until Ctrl+C
#
# The command sees DISPLAY and DBUS_SESSION_BUS_ADDRESS of the sandbox, and its
# own HOME and XDG config, state, data, cache and runtime folders, so a test never
# reads or writes the real ~/.config or ~/.local. They are thrown away at the end;
# set I3M_SANDBOX_HOME=DIR to keep them in DIR across runs. Take a screenshot
# from inside with:  import -window root shot.png
set -eu

disp=:90 size=1600x1000 comp=0 tray=0 keep=0
while getopts d:s:ctk opt; do
    case $opt in
    d) disp=$OPTARG ;;
    s) size=$OPTARG ;;
    c) comp=1 ;;
    t) tray=1 ;;
    k) keep=1 ;;
    *) sed -n '2,19s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
    esac
done
shift $((OPTIND - 1))
[ "${1:-}" = "--" ] && shift
[ $# -gt 0 ] || { echo "x11-sandbox: no command given" >&2; exit 2; }
# (inside the re-run below, DISPLAY is already the sandbox's own)
if [ -z "${I3M_SANDBOX_BUS:-}" ]; then
    case $disp in
    :0 | :0.* | "${DISPLAY:-none}") echo "x11-sandbox: $disp is a real display; pick another" >&2; exit 2 ;;
    esac
    # another sandbox (or anything) on the same number would take our clients
    n=${disp#:}
    n=${n%%.*}
    # (the lock file holds the server's pid; a server killed outright leaves it
    # behind, and Xvfb itself takes over such a stale lock)
    if [ -e "/tmp/.X$n-lock" ] && kill -0 "$(tr -d ' ' <"/tmp/.X$n-lock")" 2>/dev/null; then
        echo "x11-sandbox: display $disp is in use; pick another" >&2
        exit 2
    fi
fi

# Re-run inside a private session bus, so nothing reaches the real tray or apps.
# The bus starts no services on demand: the system's would be desktop programs
# (portals, secret services), started with whatever DISPLAY the bus has.
if [ -z "${I3M_SANDBOX_BUS:-}" ]; then
    busconf=$(mktemp "${TMPDIR:-/tmp}/i3m-sandbox-bus.XXXXXX")
    cat >"$busconf" <<'EOF'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <keep_umask/>
  <listen>unix:tmpdir=/tmp</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
EOF
    # --pdeathsig: if the bus runner is killed, this script hears of it and cleans up
    DISPLAY=$disp I3M_SANDBOX_BUS=$busconf exec dbus-run-session --config-file="$busconf" -- \
        setpriv --pdeathsig TERM "$0" -d "$disp" -s "$size" \
        $([ $comp = 1 ] && echo -c) $([ $tray = 1 ] && echo -t) $([ $keep = 1 ] && echo -k) -- "$@"
fi

dir=$(mktemp -d "${TMPDIR:-/tmp}/i3m-sandbox.XXXXXX")
pids=
# no waiting here: whatever was started dies with this script anyway (run below)
cleanup() {
    for p in $pids; do kill "$p" 2>/dev/null || :; done
    rm -rf "$dir" "$I3M_SANDBOX_BUS"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP

# nothing of the real session may leak in: its i3 socket, Wayland, the launcher's ids
unset WAYLAND_DISPLAY SWAYSOCK XAUTHORITY DESKTOP_STARTUP_ID XDG_ACTIVATION_TOKEN
# no accessibility bus or portals to reach on the private bus
export GTK_A11Y=none NO_AT_BRIDGE=1 ADW_DISABLE_PORTAL=1
export I3SOCK="$dir/i3.sock" XDG_SESSION_TYPE=x11 XDG_CURRENT_DESKTOP=i3

# nor may anything the tests write leak out into the real home (HOME too: a copy
# without a config of its own would use the one in ~/.config, and edit it)
home=${I3M_SANDBOX_HOME:-$dir/home}
mkdir -p "$home/config" "$home/state" "$home/data" "$home/cache" "$home/runtime"
chmod 700 "$home/runtime"
export HOME="$home" XDG_CONFIG_HOME="$home/config" XDG_STATE_HOME="$home/state" XDG_DATA_HOME="$home/data" \
       XDG_CACHE_HOME="$home/cache" XDG_RUNTIME_DIR="$home/runtime"
unset I3MOUSE_CONFIG

# Everything started here dies with this script, even if it is killed outright
# (setpriv --pdeathsig), so no X server or window manager is left behind.
# (exec: started with &, the function runs in a subshell, which it replaces, so
# the program is this script's own child)
run() { exec setpriv --pdeathsig TERM "$@"; }

run Xvfb "$disp" -screen 0 "${size}x24" -nolisten tcp +extension RANDR >"$dir/xvfb.log" 2>&1 &
pids="$!"
export DISPLAY=$disp
i=0
until xdpyinfo >/dev/null 2>&1; do
    i=$((i + 1))
    [ $i -lt 100 ] || { echo "x11-sandbox: Xvfb did not start:" >&2; cat "$dir/xvfb.log" >&2; exit 1; }
    sleep 0.05
done

cat >"$dir/i3.conf" <<'EOF'
# a stock-looking i3 for tests: Mod4 bindings like a typical config
set $mod Mod4
font pango:Sans 10
floating_modifier $mod
bindsym $mod+Return exec true
bindsym $mod+d exec true
bindsym $mod+h split h
bindsym $mod+v split v
bindsym $mod+f fullscreen toggle
bar {
    status_command sh -c 'echo sandbox; exec sleep 1000000'
    tray_padding 2
}
EOF
run i3 -c "$dir/i3.conf" >"$dir/i3.log" 2>&1 &
pids="$pids $!"
[ $comp = 1 ] && { run picom --backend xrender >"$dir/picom.log" 2>&1 & pids="$pids $!"; }
[ $tray = 1 ] && { run snixembed >"$dir/snixembed.log" 2>&1 & pids="$pids $!"; }
sleep 0.6   # i3, its bar and the tray take a moment

# The command and the waits run in the background, so a signal runs the
# cleanup at once instead of after the command ends.
status=0
run "$@" &
cmd=$!
pids="$pids $cmd"
wait $cmd || status=$?
if [ $keep = 1 ]; then
    echo "x11-sandbox: $disp still running; Ctrl+C ends it" >&2
    while :; do run sleep 3600 & wait $! || :; done
fi
exit $status
