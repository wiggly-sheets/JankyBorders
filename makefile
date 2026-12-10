SHELL := /bin/bash

CC = clang
FILES = src/main.c src/parse.c src/mach.c src/hashtable.c src/events.c src/windows.c src/border.c src/animation.c src/layer.m src/adaptive_color.c src/screen_capture.c src/edge_sampler.m
DEPS = $(wildcard src/*.h src/misc/*.h)
LIBS = -framework AppKit -framework CoreVideo -framework QuartzCore -framework ScreenCaptureKit -F/System/Library/PrivateFrameworks/ -framework SkyLight

VERSION ?=
ARCH ?=
REMOTE ?= origin
INSTALL_DIR ?= $(HOME)/.local/bin
RELDIR = release

# A release passes VERSION=2.1.4. The defines win over the defaults in
# src/main.c, so the binary prints the tag version and nothing else.
version_core  = $(firstword $(subst -, ,$(VERSION)))
version_major = $(word 1,$(subst ., ,$(version_core)))
version_minor = $(word 2,$(subst ., ,$(version_core)))
version_patch = $(word 3,$(subst ., ,$(version_core)))
VERSION_DEFS  = $(if $(VERSION),-DMAJOR=$(version_major) -DMINOR=$(version_minor) -DPATCH=$(version_patch))
ARCH_FLAGS    = $(if $(ARCH),-arch $(ARCH))

.DEFAULT_GOAL := help

CFLAGS ?= -std=c99 -O3 -g
# Caller-supplied CFLAGS must not drop adaptive color or the release stamp.
override CFLAGS += -DADAPTIVE_COLOR_ENABLED $(ARCH_FLAGS) $(VERSION_DEFS)
DEBUG_CFLAGS ?= -std=c99 -O0 -g -DDEBUG
# Caller-supplied DEBUG_CFLAGS must not drop adaptive color either.
override DEBUG_CFLAGS += -DADAPTIVE_COLOR_ENABLED
TEST_CFLAGS ?= -std=c99 -O0 -g -DADAPTIVE_COLOR_ENABLED
TEST_LDFLAGS ?=
SANITIZER_FLAGS = -fsanitize=address,undefined -fno-omit-frame-pointer

TEST_BIN_DIR = bin/tests
TEST_BINS = \
	$(TEST_BIN_DIR)/border-radius \
	$(TEST_BIN_DIR)/color-style \
	$(TEST_BIN_DIR)/animation-focus \
	$(TEST_BIN_DIR)/animation-tick \
	$(TEST_BIN_DIR)/animation-parse \
	$(TEST_BIN_DIR)/windows-regression \
	$(TEST_BIN_DIR)/shimmer-state \
	$(TEST_BIN_DIR)/border-geometry \
	$(TEST_BIN_DIR)/window-space \
	$(TEST_BIN_DIR)/settings-ownership \
	$(TEST_BIN_DIR)/parser-bounds \
	$(TEST_BIN_DIR)/message-payload \
	$(TEST_BIN_DIR)/config-execution \
	$(TEST_BIN_DIR)/mach-message \
	$(TEST_BIN_DIR)/renderer-swap \
	$(TEST_BIN_DIR)/adaptive-color

.PHONY: help all build install run test asan check debug 				release-artifacts release-notes release verify _require_version 				install-service update-service service-start service-stop 				service-restart service-status uninstall-service $(TEST_BINS)

help:
	@printf '%s\n' \
		'JankyBorders' \
		'' \
		'  make build                       build borders for the host architecture' \
		'  make install                     install the binary into $(INSTALL_DIR)' \
		'  make run                         install and launch borders' \
		'  make test                        check the changelog and run the tests' \
		'  make check                       syntax-check the sources' \
		'  make debug                       build an unoptimized debug binary' \
		'  make asan                        run the tests under ASan and UBSan' \
		'' \
		'  make install-service             install the launchd service' \
		'  make update-service              update the installed binary and plist' \
		'  make service-start               start the launchd service' \
		'  make service-stop                stop the launchd service' \
		'  make service-restart             restart the launchd service' \
		'  make service-status              print the launchd service status' \
		'  make uninstall-service           remove the launchd service' \
		'' \
		'  make release-artifacts VERSION=2.1.4   build the release archives into release/' \
		'  make verify VERSION=2.1.4              check the archives and the reported version' \
		'  make release-notes VERSION=2.1.4       print the changelog section' \
		'  make release VERSION=2.1.4             changelog bump, test, build, commit, tag' \
		'' \
		'  make clean                       remove bin/ and release/'

all: build

build: bin/borders

bin/borders: $(FILES) $(DEPS) | bin
	$(CC) $(CFLAGS) $(FILES) -o $@ $(LIBS)

debug: bin/debug

bin/debug: $(FILES) $(DEPS) | bin
	$(CC) $(DEBUG_CFLAGS) $(FILES) -o $@ $(LIBS)

test: $(TEST_BINS)
	./scripts/changelog.sh check
	@for test_binary in $(TEST_BINS); do $$test_binary || exit 1; done

asan: TEST_CFLAGS += $(SANITIZER_FLAGS)
asan: TEST_LDFLAGS += $(SANITIZER_FLAGS)
asan: test

check:
	$(CC) -std=c99 -O0 -Wall -Wextra -DADAPTIVE_COLOR_ENABLED -fsyntax-only $(FILES)

install-service: bin/borders
	scripts/local-service install

update-service: bin/borders
	scripts/local-service update

service-start: bin/borders
	scripts/local-service start

service-stop:
	scripts/local-service stop

service-restart: bin/borders
	scripts/local-service restart

service-status:
	scripts/local-service status

uninstall-service:
	scripts/local-service uninstall

$(TEST_BIN_DIR)/border-radius: tests/border_radius_test.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $< $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/color-style: tests/color_style_test.c src/hashtable.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/animation-focus: tests/animation_focus_test.c src/hashtable.c src/adaptive_color.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/animation-tick: tests/animation_tick_test.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $< $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/animation-parse: tests/animation_parse_test.c src/hashtable.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/windows-regression: tests/windows_regression_test.c src/hashtable.c src/adaptive_color.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/shimmer-state: tests/shimmer_state_test.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $< $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/border-geometry: tests/border_geometry_test.c src/hashtable.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/window-space: tests/window_space_test.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $< $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/settings-ownership: tests/settings_ownership_test.c src/hashtable.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/parser-bounds: tests/parser_bounds_test.c src/hashtable.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/message-payload: tests/message_payload_test.c src/parse.c src/hashtable.c src/mach.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) -ffunction-sections $^ $(TEST_LDFLAGS) -Wl,-dead_strip $(LIBS) -o $@

$(TEST_BIN_DIR)/config-execution: tests/config_execution_test.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $< $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/mach-message: tests/mach_message_test.c src/mach.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/renderer-swap: tests/renderer_swap_test.c src/adaptive_color.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(TEST_LDFLAGS) $(LIBS) -o $@

$(TEST_BIN_DIR)/adaptive-color: tests/adaptive_color_test.c src/adaptive_color.c | $(TEST_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(TEST_LDFLAGS) $(LIBS) -o $@

bin:
	mkdir -p $@

$(TEST_BIN_DIR): | bin
	mkdir -p $@

_require_version:
	@if [ -z "$(VERSION)" ]; then \
		echo "error: $(MAKECMDGOALS) needs a version, for example: make $(MAKECMDGOALS) VERSION=1.2.3" >&2; \
		exit 1; \
	fi

release-artifacts: _require_version
	rm -rf $(RELDIR)
	mkdir -p $(RELDIR)
	rm -rf bin
	$(MAKE) build ARCH=arm64 VERSION=$(VERSION)
	gzip -n -c bin/borders > $(RELDIR)/borders-$(version_core)-arm64-macos.gz
	rm -rf bin
	$(MAKE) build ARCH=x86_64 VERSION=$(VERSION)
	gzip -n -c bin/borders > $(RELDIR)/borders-$(version_core)-x86_64-macos.gz
	cd $(RELDIR) && shasum -a 256 borders-*-macos.gz > checksums.txt
	cd $(RELDIR) && shasum -a 256 -c checksums.txt
	@cat $(RELDIR)/checksums.txt

verify: _require_version
	@set -e; \
	cd $(RELDIR); \
	shasum -a 256 -c checksums.txt; \
	for arch in arm64 x86_64; do \
		tmp=$$(mktemp -d); \
		gunzip -c "borders-$(version_core)-$$arch-macos.gz" > "$$tmp/borders"; \
		chmod 0555 "$$tmp/borders"; \
		got=$$(lipo -archs "$$tmp/borders"); \
		if [ "$$got" != "$$arch" ]; then \
			echo "error: $$arch archive holds $$got" >&2; exit 1; \
		fi; \
		reported=$$("$$tmp/borders" --version); \
		if [ "$$reported" != "borders-v$(version_core)" ]; then \
			echo "error: the artifact reports $$reported, expected borders-v$(version_core)" >&2; exit 1; \
		fi; \
		rm -rf "$$tmp"; \
		echo "verified $$arch $$reported"; \
	done

install: build
	install -d "$(INSTALL_DIR)"
	install -m 0555 bin/borders "$(INSTALL_DIR)/borders"

run: install
	"$(INSTALL_DIR)/borders"

release-notes: _require_version
	@./scripts/changelog.sh notes "$(VERSION)"

release: _require_version
	APP_NAME="borders" REMOTE="$(REMOTE)" ./scripts/release.sh "$(VERSION)"

clean:
	rm -rf bin $(RELDIR)
