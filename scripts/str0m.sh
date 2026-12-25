#!/bin/sh
# Usage: str0m.sh <interop> <clip> <command that answers on a control port>...
# Connects with str0m (`rtc-peer`), in all four
# combinations of roles.
set -eu
interop=$1 clip=$2
shift 2
log=$(mktemp)
pid=
trap 'if [ -n "$pid" ]; then kill "$pid" 2>/dev/null || true; fi; rm -f "$log"' EXIT
port=47110
for ice in controlling controlled; do
	for dtls in client server; do
		port=$((port + 1))
		echo "$ice, DTLS $dtls:"
		"$@" "$port" >"$log" 2>&1 &
		pid=$!
		tries=0
		while kill -0 "$pid" 2>/dev/null && ! grep -q "^ready" "$log"; do
			tries=$((tries + 1))
			[ "$tries" -lt 50 ] || break
			sleep 0.1
		done
		if ! "$interop" call "127.0.0.1:$port" "$ice" "$dtls" "$clip"; then
			echo "the other side said:" >&2
			tail -n 20 "$log" >&2
			exit 1
		fi
		wait "$pid"
		pid=
	done
done
