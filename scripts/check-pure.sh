#!/bin/sh
# Refuses I/O, clocks, randomness and native code in the library, and Blood's own cryptography
# everywhere. The compiler does not enforce `caps: []` for a workspace member.
set -eu
cd "$(dirname "$0")/.."
failed=0

# Prints the offending lines of the files that it reads the names of. Comments are ignored.
# Address types are plain data, although they live in std.sys.
scan() {
	xargs awk -v pattern="$1" '
		{
			line = $0
			sub(/\/\/.*/, "", line)
			gsub(/std\.sys\.(SocketAddr|IpAddr|Ipv4Addr|Ipv6Addr|IpFamily)/, "", line)
			if (line ~ pattern) print FILENAME ":" FNR ": " $0
		}'
}

sources() { find "$@" -name '*.blood' -type f ! -name '*_tests.blood' ! -path '*/.blood/*' ! -path '*/.build/*'; }

library=$(sources rtc)
[ -n "$library" ] || { echo "check-pure: no files" >&2; exit 1; }
found=$(echo "$library" | scan 'std\.(sys|os|perf|tasks|sync|Unsafe|ffi)([^A-Za-z0-9_]|$)|extern service|(^|[^A-Za-z0-9_])provide([^A-Za-z0-9_]|$)|ffi:')
[ -z "$found" ] || { echo "$found"; failed=1; }

found=$(sources . | scan 'std\.crypto|(^|[^A-Za-z0-9_.])tls\.|name: "tls"')
[ -z "$found" ] || { echo "$found"; failed=1; }

[ "$failed" -eq 0 ] || { echo "check-pure: refused" >&2; exit 1; }
