# Every check runs locally with the same command as in CI.
BLOOD ?= blood
JOBS ?= 6
# How long `make fuzz` spends on each test.
FUZZ ?= 30s
# The seeds of `make seeds`, as START:COUNT.
SEEDS ?= 0:200

# Blood refuses links inside a package, which some cargo setups make for `target`.
export CARGO_TARGET_DIR := $(CURDIR)/.build/rust

.PHONY: check lint pure test fuzz seeds example outside installed interop-build str0m chrome firefox safari deny

check: export BLOOD_NO_VERDICT_CACHE := 1
check: pure lint test example

.PHONY: test-cached
test-cached: export BLOOD_DB = $(TEST_DB)
test-cached:
	@case "$$BLOOD_DB" in /*) ;; *) echo "set TEST_DB to an absolute path for this checkout" >&2; exit 2;; esac
	$(MAKE) test

# The library itself has no I/O, clock, randomness or native code.
pure:
	./scripts/check-pure.sh

# This covers every package of the workspace, like `test`.
lint:
	$(BLOOD) check .
	$(BLOOD) lint .

test:
	$(BLOOD) test .

# Hostile bytes for every parser and state machine.
fuzz:
	$(BLOOD) test . -k trap --fuzz $(FUZZ)

# The tests with random packets, losses and delays, on more seeds than `make test` takes.
seeds:
	$(BLOOD) test . --seeds $(SEEDS)

example:
	mkdir -p .build
	cd example && $(BLOOD) build example.main -o ../.build/example --dev
	.build/example

# Uses the last commit from another project.
outside:
	./scripts/outside.sh $(BLOOD)

# Uses the published version, with the commands of the README. Run it after a release.
installed:
	./scripts/installed.sh $(BLOOD) ".Stdio, .Random"

# The runs against other implementations.
interop-build:
	mkdir -p .build
	cd interop && $(BLOOD) build interop.main -o ../.build/interop

# Needs Rust.
str0m: interop-build
	cargo build --release --locked --manifest-path interop/str0m/Cargo.toml -j $(JOBS)
	./scripts/str0m.sh .build/interop interop/clip.h264 .build/rust/release/rtc-peer

# On macOS, with the browser installed. Halfway nothing is sent for so many seconds, longer than browsers
# report on a silent stream and the circuit breaker waits.
STILL ?= 30
chrome firefox safari: interop-build
	./scripts/browser.sh .build/interop interop/clip.h264 $@ $(STILL)

# The licenses of what the str0m program uses.
deny:
	cd interop/str0m && cargo deny check licenses bans sources

# Run in a Linux container with only loopback and coturn installed.
.PHONY: coturn chromium-turn
coturn: interop-build
	sh scripts/coturn.sh

chromium-turn: interop-build
	sh scripts/coturn.sh chromium $(STILL)

# Exercise the selected compiler even when the workspace pins a different version.
.PHONY: compat
compat: export BLOOD_TOOLCHAIN := local
compat: export BLOOD_NO_VERDICT_CACHE := 1
compat:
	$(BLOOD) --version
	$(MAKE) -j1 check
