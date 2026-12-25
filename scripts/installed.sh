#!/bin/sh
# Usage: installed.sh <blood> <caps>
# Runs the example in a new project that adds the published library with the commands of the README.
# Needs the network, and the tag in those commands has to exist.
set -eu
blood=$(command -v "$1")
case $blood in /*) ;; *) blood=$PWD/$blood ;; esac
caps=$2
repo=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

grep '^blood pkg add ' "$repo/README.md" >"$work/commands" || { echo "no commands in the README" >&2; exit 1; }
printf 'Package {\n    name: "example"\n    src: "."\n    caps: [%s]\n    deps: []\n}\n' "$caps" >"$work/package.blood"
cp "$repo/example/main.blood" "$work/main.blood"
cd "$work"
while read -r _ arguments; do
    echo "blood $arguments"
    # shellcheck disable=SC2086
    "$blood" $arguments </dev/null
done <commands
"$blood" build example.main -o example --dev
./example
