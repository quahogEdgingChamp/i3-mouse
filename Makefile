# i3-mouse. `make` builds for this OS, `make test` runs the engine tests.

CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Isrc -Ibuild
PREFIX  ?= $(HOME)/.local

CORE    := src/keys.c src/config.c src/engine.c src/selftest.c build/default_config.o
UNAME   := $(shell uname -s)

ifeq ($(UNAME),Darwin)
  PLATFORM_SRC := src/macos/macos.m
  PLATFORM_LIBS := -framework Cocoa -framework ApplicationServices -framework QuartzCore
  PLATFORM_CFLAGS := -fobjc-arc -Wall -Wextra -Wno-unused-parameter -Isrc -Ibuild -O2 -g
else ifeq ($(UNAME),Linux)
  X11_PKGS := x11 xtst xrandr xrender xft xext xi
  PLATFORM_SRC := src/x11/x11.c
  PLATFORM_LIBS := $(shell pkg-config --libs $(X11_PKGS)) -lm
  PLATFORM_CFLAGS := $(CFLAGS) -D_GNU_SOURCE $(shell pkg-config --cflags $(X11_PKGS))
endif

.PHONY: all test clean app install uninstall

VERSION  := $(shell sed -n 's/^\#define VERSION "\(.*\)"/\1/p' src/main.c)
APP      := build/I3Mouse.app
APPDIR   ?= $(HOME)/Applications
AGENT    := $(HOME)/Library/LaunchAgents/local.i3mouse.plist
# Signing identity. "-" is ad-hoc: macOS then forgets the Accessibility
# permission on every rebuild. See README for a stable self-signed identity.
SIGN     ?= -

all: build/i3-mouse

build:
	mkdir -p build

build/default_conf.inc: config/default.conf | build
	cd config && xxd -i default.conf > ../$@

build/default_config.o: src/default_config.c build/default_conf.inc
	$(CC) $(CFLAGS) -c $< -o $@

build/i3-mouse: src/main.c $(CORE) $(PLATFORM_SRC) src/*.h | build
	$(CC) $(CFLAGS) -c src/keys.c -o build/keys.o
	$(CC) $(CFLAGS) -c src/config.c -o build/config.o
	$(CC) $(CFLAGS) -c src/engine.c -o build/engine.o
	$(CC) $(CFLAGS) -c src/main.c -o build/main.o
	$(CC) $(CFLAGS) -c src/selftest.c -o build/selftest.o
	$(CC) $(PLATFORM_CFLAGS) -c $(PLATFORM_SRC) -o build/platform.o
	$(CC) build/keys.o build/config.o build/engine.o build/main.o build/selftest.o build/default_config.o \
	      build/platform.o $(PLATFORM_LIBS) -o $@

build/test_engine: tests/test_engine.c $(CORE) src/*.h | build
	$(CC) $(CFLAGS) -fsanitize=address,undefined tests/test_engine.c src/keys.c src/config.c \
	      src/engine.c src/default_config.c -lm -o $@

test: build/test_engine
	./build/test_engine

# ---- macOS app bundle, login item ------------------------------------------
app: build/i3-mouse
	rm -rf $(APP)
	mkdir -p $(APP)/Contents/MacOS
	sed 's/@VERSION@/$(VERSION)/' packaging/macos/Info.plist > $(APP)/Contents/Info.plist
	cp build/i3-mouse $(APP)/Contents/MacOS/i3-mouse
	codesign --force --sign "$(SIGN)" --identifier local.i3mouse $(APP)

install: app
	mkdir -p "$(APPDIR)" "$(PREFIX)/bin" "$(HOME)/Library/LaunchAgents" "$(HOME)/Library/Logs"
	-launchctl bootout gui/$$(id -u)/local.i3mouse 2>/dev/null
	rm -rf "$(APPDIR)/I3Mouse.app"
	cp -R $(APP) "$(APPDIR)/I3Mouse.app"
	ln -sf "$(APPDIR)/I3Mouse.app/Contents/MacOS/i3-mouse" "$(PREFIX)/bin/i3-mouse"
	sed -e 's|@APP@|$(APPDIR)/I3Mouse.app|' -e 's|@LOG@|$(HOME)/Library/Logs/i3-mouse.log|' \
	    packaging/macos/local.i3mouse.plist > "$(AGENT)"
	launchctl bootstrap gui/$$(id -u) "$(AGENT)"
	@echo "Installed. Turn I3Mouse on in Privacy & Security > Accessibility (Device Control and Data Access on macOS 27+), then press Cmd+M."

uninstall:
	-launchctl bootout gui/$$(id -u)/local.i3mouse 2>/dev/null
	rm -rf "$(APPDIR)/I3Mouse.app" "$(AGENT)" "$(PREFIX)/bin/i3-mouse"

clean:
	rm -rf build
