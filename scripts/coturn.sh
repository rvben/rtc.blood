#!/bin/sh
# Run only in a disposable Linux network namespace with no external interfaces.
set -eu
# Ignore metadata files and inactive kernel tunnel devices in an isolated namespace.
isolated() {
    [ -d /sys/class/net/lo ] || return 1
    for device in /sys/class/net/*; do
        [ -d "$device" ] || continue
        [ "$device" != /sys/class/net/lo ] || continue
        flags=$(cat "$device/flags") || return 1
        [ -n "$flags" ] && [ $((flags & 1)) -eq 0 ] || return 1
    done
}
if ! isolated; then
    echo "Run inside a Linux container with only loopback (--network none)." >&2
    exit 1
fi
work=$(mktemp -d)
server=
finish() {
    if [ -n "$server" ]; then
        kill "$server" 2>/dev/null || true
        wait "$server" 2>/dev/null || true
    fi
    rm -f "$work/server.log" "$work/server.pid"
    rmdir "$work"
}
trap finish EXIT
turnserver -n --listening-ip=127.0.0.1 --relay-ip=127.0.0.1 --allow-loopback-peers \
    --no-cli --no-tls --no-dtls --no-multicast-peers --realm=example.org \
    --lt-cred-mech --user=viewer:example --log-file=stdout --simple-log \
    --relay-threads=1 --pidfile="$work/server.pid" >"$work/server.log" 2>&1 &
server=$!
sleep 1
kill -0 "$server" || { tail -12 "$work/server.log" >&2; exit 1; }
for transport in udp tcp; do
    echo "TURN over $transport"
    timeout 15 .build/interop relay "$transport"
done
if [ "${1:-}" = chromium ]; then
    ./scripts/browser.sh .build/interop interop/clip.h264 chromium "${2:-0}"
fi
