#!/bin/sh
# Usage: outside.sh <blood>
# Builds the example as a project of its own that fetches the last commit with Git, as others do.
# Blood accepts less in a fetched package than in the workspace.
set -eu
blood=$1
repo=$(cd "$(dirname "$0")/.." && pwd)
rev=$(git -C "$repo" rev-parse HEAD)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cat >"$work/package.blood" <<EOF
Package {
    name: "outside"
    src: "."
    caps: [.Stdio, .Random]
    deps: [
        Dep { name: "rtc", source: .Git { url: "file://$repo", rev: "$rev", path: "rtc" } }
        Dep { name: "rtc.openssl", source: .Git { url: "file://$repo", rev: "$rev", path: "openssl" }, allow_ffi: true }
    ]
}
EOF
sed 's/^namespace example$/namespace outside/' "$repo/example/main.blood" >"$work/main.blood"
cd "$work"
# Blood refuses file:// addresses in the dependencies of a dependency without this.
export BLOOD_PKG_ALLOW_LOCAL=1
"$blood" pkg lock
"$blood" build outside.main -o outside --dev
./outside
