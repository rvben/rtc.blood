# rtc

A WebRTC transport in [Blood](https://github.com/anomalyco/blood) that does no I/O. You pass in packets, the time and
random bytes, and it says what to send and when to call again. ICE, DTLS, SRTP, SCTP and the rest are plain Blood,
written from the standards.

> **Experimental, and not audited.** Nobody outside this project has reviewed this code, and it terminates DTLS and
> parses packets from strangers. Do not rely on it to protect anything that matters. Blood itself is pre-alpha.

It was written to send a desktop to a browser or to another program, and its choices follow from that.

| Part | What it does |
|---|---|
| ICE, STUN, TURN | Host, reflexive and relayed candidates, trickle, restart. TURN over UDP or TCP |
| DTLS | 1.2 with one cipher suite and certificates on both sides |
| SRTP, SRTCP | AES-GCM and AES128-CM-SHA1-80 |
| RTP, RTCP | H.264, H.265 and Opus, NACK with RTX, keyframe requests, bandwidth estimation, pacing |
| SCTP | Data channels, reliable or not, ordered or not |
| SDP | Offers to browsers, and their answers |

For an SFU, LiveKit, or a stack without native code, look at
[blood-rtc](https://github.com/CapacityLove/blood-rtc), which is another project.

## Use it

```sh
blood pkg add github:rvben/rtc.blood@v0.1.2 --path rtc
blood pkg add github:rvben/rtc.blood@v0.1.2 --path openssl --name rtc.openssl --allow-ffi
```

`rtc` has no dependencies, capabilities or native code. It needs a provider of `rtc.crypto.Primitives`. The second
package, `rtc.openssl`, is one on libcrypto of the OpenSSL on your system (3.5 and 4.1 are tested). It finds these:

- Linux: the development package of your distribution, such as `libssl-dev`.
- macOS on Apple silicon: `brew install openssl`, linked into `/opt/homebrew`.

For anything else, such as Windows or an Intel Mac, copy `openssl/` into your project and change its `package.blood`,
or write a provider of your own.

A peer is driven like this:

```blood
let peer = rtc.peer.Peer.new(now, rtc.peer.Config.new(controlling, key, certificate), seed)?
peer.add_local(rtc.ice.Candidate.host(address, 65535))
peer.connect(now, move remote)?   // what your signaling brought from the other side. False if it is not usable

// Then again and again:
while peer.poll_transmit() is .Some(t) { /* send t.packet from t.path.local to t.path.remote */ }
while peer.poll_event() is .Some(e) { /* connected, a frame, a message, ... */ }
/* wait for a datagram, or until peer.deadline() */
peer.handle_packet(now, local, from, datagram)?
peer.handle_timeout(now)?
```

- [`example/main.blood`](example/main.blood) exchanges a message between two peers and calls `Peer.leave` after the echo.
  Run `make example` in the workspace or `make installed` to check the published packages above.
- [`interop/udp.blood`](interop/udp.blood) is the same loop with UDP sockets and a clock.
- [`interop/browser.blood`](interop/browser.blood) sends video to a browser with `Peer.offer` and `Peer.accept`.

Signaling is yours, and so is its security: whoever can change the fingerprint in it can take over the connection.

## What it does not do

- DTLS 1.3, session resumption, or server cookies.
- Answer an offer. Our side always makes the offer. Two programs that both use `rtc` need no SDP.
- More than one video stream in an offer, simulcast, VP8, VP9 or AV1.
- Encode, decode or capture anything, or hide lost sound.
- ICE over TCP.
- Resolve names. It skips a candidate with an mDNS name, so resolve that first.
- TLS to a TURN server. You can carry the TURN messages over a TLS stream of your own.
- Path MTU discovery. Datagrams are at most 1200 bytes.

## When the network changes or goes away

These rules are of our own design. None of them needs signaling.

- **The other side gets another address**, because a router forgot a mapping or the machine took another line. That
  address becomes the path when a protected packet with a new number came from it, a check to it was answered, and
  nothing came over the old path for half a second, or for two round trips when those take longer (7.5 seconds when
  only checks come from the new one). This follows the path validation and migration of RFC 9000 and section 6 of RFC
  9146. Who only copies packets cannot take over the path while the real ones still arrive.
- **A better path works only after another one is chosen**, such as a cable that carries nothing in its first second.
  The controlling side then measures both, five times and 100 ms apart, and chooses again when the better one answered
  every time and takes less than three quarters of the time. A direct path replaces a relay without measuring. RFC 8445
  (section 8.1.1) allows one choice, and lets the other side use the best of several, which is the last one here. A side
  that stays where it was is not asked again, or after half a minute when that is a relay.
- **The two sides send on different paths**, because a choice got lost or came late. The side that does not choose then
  goes where the other one sends, also between addresses of its own, by the rule for another address above. That the
  other side answers checks on the old path does not count: an agent answers on every path. The side that chooses only
  follows to another address of the other side, and waits longer, so that the two do not swap places. Without any data
  it takes several checks to notice, which is up to 35 seconds.
- **The other side stops answering**: nothing for four round trips (1 to 5 seconds) after something went out that it has
  to answer, and no answer to a check either. The video, the sound and the timers of SCTP then stand still, and a check
  goes out every half second. With the first answer everything that waited goes out at once, the video with a keyframe
  and at the rate that it had. After 30 seconds without consent the connection ends, as RFC 7675 says. Not covered is a
  network that blocks only our way out while the other side keeps sending: what waits is a few seconds late after that.
- **The circuit breaker stops the video because nothing arrives or nobody reports.** That is a pause (`Paused`): the
  video goes on by itself when the other side answers a check, and not before the pause lasted as long as the trouble
  took to show, as section 4.5 of RFC 8083 asks. Congestion stops the video for good (`Stopped`), and so does a stream
  of which nothing ever arrived. `Peer.is_paused` tells whether encoding makes sense.

Two changes need a new connection: a new address of this side itself, and an address behind a relay that has no
permission there yet.

A program that continues over a new connection can end the old one with `Peer.leave` without sending a goodbye.
On a reliable channel, `Peer.delivered` counts consecutive messages acknowledged from the start of the channel.
On a partially reliable channel it also counts messages the sender gave up on.

## Where it differs from RFC 8083

The circuit breaker stops the video when it does harm or when nobody receives it. In these points it is not the letter
of the standard:

- It takes its loss rate from the transport feedback, not from the fraction lost in the reports. Packets that get lost
  in one short pause of the path count as one loss, as TCP would see them. Without such feedback the fraction lost decides.
- The rate at which it would act also limits the bandwidth estimate, at 70% of it, once the stream sends 30% of that rate.
- The unusable media of section 4.4 is left to you.

## What was tested

| Against | Result |
|---|---|
| str0m 0.26, both ICE roles and both DTLS roles (`make str0m`) | Passes on Linux x86-64: 60 frames and 4 messages there and back |
| Chrome on macOS (`make chrome`) | Passes: 60 of 60 frames decoded with 30 seconds of silence halfway, all messages came back |
| Firefox on macOS (`make firefox`) | Passes, the same |
| The same two browsers, with their processes stopped for 5 seconds during a video | The video was held within 2 seconds. It and the messages went on when the browser did. Run by hand |
| Safari 27.3.1 on macOS (`make safari`) | All messages returned and 60 of 60 frames decoded across a 30-second pause. The page read frame numbers from both halves in 29 display callbacks |
| coturn over UDP and TCP (`make coturn`) | Checks allocation, a channel echo and release on loopback |
| Chromium 156 on Linux arm64 via coturn (`make chromium-turn`) | The browser selected a UDP relay, decoded 60 frames and returned all messages |

`make check` runs the tests. They pass on macOS (Apple silicon) and Linux (x86-64) with Blood 0.0.21 and 0.0.23.
The suite includes a minute of simulated 5% packet loss with an address change halfway through. It checks
video delivery and messages on the same data channel before and after the move.

Run `make coturn` in a disposable Linux container with only loopback (`--network none`), Blood, a C compiler,
OpenSSL development files, Make, timeout and coturn. It starts its own server on port 3478. The relay test
uses the TURN client directly. For a browser on the other end of the relay, run `make chromium-turn`
in that container with `chromium-headless-shell` installed. Chromium needs a working browser sandbox
when launched directly. The browser only gathers relay candidates. The test also checks the selected
local candidate in the browser statistics. Both endpoints run on one machine.

The Linux run above used Docker's default root user, which Chromium refuses with its sandbox enabled.
Only inside a disposable container with no external network, no secrets and no writable host mounts,
we used this launcher for the local test page. Leave the browser sandbox enabled on the host.

```sh
launcher=$(mktemp)
printf '%s\n' '#!/bin/sh' 'exec chromium-headless-shell --no-sandbox --disable-dev-shm-usage "$@"' > "$launcher"
chmod +x "$launcher"
CHROMIUM="$launcher" make chromium-turn
```

For `make safari`, click **Start playback** in the tab that opens and keep it visible. The direct browser
tests and `make chromium-turn` pause sending for 30 seconds halfway through the clip by default.
Decoding all frames can leave a paused video showing one picture. The test checks for playback and
reads the frame numbers on both sides of the pause. A display callback can cover several frames.

`make seeds` repeats the tests with simulated networks on more seeds, and passed on 1,000. `make fuzz` gives hostile
bytes to every parser and state machine. `make outside` uses the library from another project,
and `make installed` does so with the commands above and the published version.

For quick reruns, use `make test-cached TEST_DB="$HOME/.cache/blood$PWD/tests"`.
Keep this database private to one trusted checkout at a stable path.
Blood can reuse passing results for unchanged tests. `make check` runs the full suite.

## Try another compiler

From the repository root, run the checks and [example](example/main.blood)
with a specific Blood executable. Use an absolute path to the unpacked compiler.

```sh
make compat BLOOD=/path/to/blood
```

The target prints the compiler version, ignores workspace toolchain pins for this
run and reruns the tests without cached verdicts.
The checks require OpenSSL and a C compiler.

## Related Blood libraries

- [rtsp.blood](https://github.com/rvben/rtsp.blood) Negotiate camera streams and parse RTSP, SDP and RTP packets.
- [bitstream.blood](https://github.com/rvben/bitstream.blood) Read H.264 and H.265 picture headers for hardware decoding.
- [h264.blood](https://github.com/rvben/h264.blood) Decode progressive H.264 video into YCbCr planes in pure Blood.
- [onvif.blood](https://github.com/rvben/onvif.blood) Discover cameras, request stream URLs and control pan, tilt and zoom.
- [mqtt.blood](https://github.com/rvben/mqtt.blood) Publish events and subscribe to commands over MQTT 3.1.1.
- [vision.blood](https://github.com/rvben/vision.blood) Prepare images for detection, measure motion and track objects.
- [onnx.blood](https://github.com/rvben/onnx.blood) Run float32 models with an installed copy of ONNX Runtime.

## License

MIT, see [LICENSE](LICENSE). OpenSSL is not included and has its own license (Apache-2.0).

The license covers this code only. H.264 and H.265 are covered by patents, and a program that encodes or decodes them
may need a license for those.
