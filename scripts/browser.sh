#!/bin/sh
# Usage: browser.sh <interop> <clip> <chrome|firefox|safari|chromium> [seconds]
# Connects our stack with a browser. Chrome, Chromium and Firefox run without a window and with a profile of
# their own. Safari can do neither: this opens a page in the Safari of whoever runs it. Halfway nothing
# is sent for that many seconds.
set -eu
interop=$1 clip=$2 browser=$3 still=${4:-0}
page=$(dirname "$0")/../interop/page.html
work=$(mktemp -d)
browser_pid= interop_pid=
quit() {
	# The shell reports each process that it ends.
	exec 2>/dev/null
	if [ -n "$interop_pid" ]; then kill "$interop_pid" 2>/dev/null || true; fi
	if [ -n "$browser_pid" ]; then
		# A browser that is killed at once can leave its helper processes behind.
		kill "$browser_pid" 2>/dev/null || true
		tries=0
		while kill -0 "$browser_pid" 2>/dev/null && [ "$tries" -lt 50 ]; do
			tries=$((tries + 1))
			sleep 0.1
		done
		kill -9 "$browser_pid" 2>/dev/null || true
		wait "$browser_pid" 2>/dev/null || true
	fi
	rm -rf "$work"
}
trap quit EXIT

"$interop" browser "$page" "$clip" "$still" >"$work/log" 2>&1 &
interop_pid=$!
tries=0
while ! grep -q '^open ' "$work/log"; do
	tries=$((tries + 1))
	if [ "$tries" -ge 100 ] || ! kill -0 "$interop_pid" 2>/dev/null; then
		cat "$work/log" >&2
		exit 1
	fi
	sleep 0.1
done
url=$(sed -n 's/^open //p' "$work/log")
if [ "$browser" = chromium ]; then url="$url#turn"; fi
mkdir "$work/profile"
case $browser in
chrome)
	# On a busy Mac, Chrome's hardware decoder can drop the first keyframe after it has arrived. A
	# desktop then sends a new one, but the clip cannot. This test is about our stack, so the
	# browser decodes in software.
	"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless=new --no-first-run \
		--no-default-browser-check --autoplay-policy=no-user-gesture-required --disable-accelerated-video-decode \
		"--user-data-dir=$work/profile" "$url" >/dev/null 2>&1 &
	browser_pid=$!
	;;
chromium)
	"${CHROMIUM:-chromium-headless-shell}" --allow-loopback-in-peer-connection --no-first-run --no-default-browser-check \
		--autoplay-policy=no-user-gesture-required --disable-accelerated-video-decode \
		"--user-data-dir=$work/profile" "$url" >"$work/chromium.log" 2>&1 &
	browser_pid=$!
	;;
firefox)
	cat >"$work/profile/user.js" <<-'EOF'
		user_pref("media.autoplay.default", 0);
		user_pref("media.peerconnection.ice.loopback", true);
		user_pref("media.peerconnection.ice.obfuscate_host_addresses", false);
		user_pref("browser.shell.checkDefaultBrowser", false);
		user_pref("datareporting.policy.dataSubmissionEnabled", false);
		user_pref("toolkit.telemetry.reportingpolicy.firstRun", false);
	EOF
	/Applications/Firefox.app/Contents/MacOS/firefox -headless -no-remote -profile "$work/profile" "$url" >/dev/null 2>&1 &
	browser_pid=$!
	;;
safari) open -a Safari "$url#start" ;;
*)
	echo "the browser must be chrome, firefox, safari or chromium" >&2
	exit 1
	;;
esac
echo "$browser:"
status=0
wait "$interop_pid" || status=$?
interop_pid=
cat "$work/log"
if [ "$browser" = chromium ] && ! grep -q '^  local_candidate relay$' "$work/log"; then
	tail -5 "$work/chromium.log" >&2
	echo "Chromium did not report a selected relay candidate" >&2
	exit 1
fi
exit "$status"
