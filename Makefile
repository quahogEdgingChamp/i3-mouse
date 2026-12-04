# i3-mouse
#   make            build the program for this OS
#   make test       engine tests (AddressSanitizer + UBSan)
#   make app        macOS: build/i3-mouse.app, signed
#   make install    macOS: copy the app to /Applications and open it
#   make dmg        macOS: build/i3-mouse-VERSION.dmg
#   make release    macOS: the DMG as a release on the git remote (Forgejo/Gitea)
#   make shots      macOS: render every window into docs/images

CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Isrc -Ibuild
PREFIX  ?= $(HOME)/.local
VERSION := $(shell sed -n 's/^\#define I3M_VERSION "\(.*\)"/\1/p' src/version.h)

CORE    := src/keys.c src/config.c src/engine.c src/selftest.c
UNAME   := $(shell uname -s)

# glibc hides POSIX and XSI names (strtok_r, M_SQRT1_2) under strict -std=c11;
# macOS shows them by default
ifeq ($(UNAME),Linux)
CFLAGS  += -D_DEFAULT_SOURCE
endif

.PHONY: all test clean app install uninstall dmg release shots

all: build/i3-mouse

build:
	mkdir -p build

build/default_conf.inc: config/default.conf | build
	cd config && xxd -i default.conf > ../$@

build/default_config.o: src/default_config.c build/default_conf.inc
	$(CC) $(CFLAGS) $(ARCHFLAGS) -c $< -o $@

# SANITIZE= runs the tests without the sanitizer runtimes (Fedora: libasan, libubsan)
SANITIZE ?= -fsanitize=address,undefined

build/test_engine: tests/test_engine.c $(CORE) src/*.h build/default_conf.inc | build
	$(CC) $(CFLAGS) $(SANITIZE) tests/test_engine.c src/keys.c src/config.c \
	      src/engine.c src/default_config.c -lm -o $@

test: build/test_engine
	./build/test_engine

clean:
	rm -rf build

ifeq ($(UNAME),Darwin)
# ---------------------------------------------------------------- macOS
MACOS_MIN := 14.0
ARCH      ?= $(shell uname -m)
TARGET    := $(ARCH)-apple-macos$(MACOS_MIN)
ARCHFLAGS := -target $(TARGET)
SWIFT_SRC := $(wildcard src/macos/ui/*.swift)
FRAMEWORKS := -framework Cocoa -framework ApplicationServices -framework QuartzCore -framework Carbon \
              -framework IOKit -framework ServiceManagement -framework SwiftUI
OBJS := build/keys.o build/config.o build/engine.o build/main.o build/selftest.o build/default_config.o \
        build/macos.o build/ui.o

APP      := build/i3-mouse.app
APPDIR   ?= /Applications
# A stable self-signed identity keeps the Accessibility permission across
# rebuilds (see scripts/signing-identity.sh). SIGN=- signs ad hoc instead.
SIGN     ?= $(shell scripts/signing-identity.sh 2>/dev/null || echo -)
KEYCHAIN := $(shell scripts/signing-identity.sh --keychain)
SIGNFLAGS = --force --sign "$(SIGN)" $(if $(filter -,$(SIGN)),,--keychain "$(KEYCHAIN)") --timestamp=none

build/%.o: src/%.c src/*.h | build
	$(CC) $(CFLAGS) $(ARCHFLAGS) -c $< -o $@

build/macos.o: src/macos/macos.m src/*.h src/macos/app.h | build
	$(CC) $(ARCHFLAGS) -fobjc-arc -O2 -g -Wall -Wextra -Wno-unused-parameter -Isrc -Ibuild -c $< -o $@

build/ui.o: $(SWIFT_SRC) src/macos/bridge.h src/macos/app.h src/*.h | build
	swiftc -O -g -wmo -parse-as-library -module-name I3MouseUI -target $(TARGET) \
	       -import-objc-header src/macos/bridge.h -c $(SWIFT_SRC) -o $@

build/i3-mouse: $(OBJS)
	swiftc -target $(TARGET) $(OBJS) $(FRAMEWORKS) -o $@

build/AppIcon.icns: packaging/macos/make-icon.swift src/macos/ui/Brand.swift | build
	swiftc -O -parse-as-library -target $(TARGET) packaging/macos/make-icon.swift src/macos/ui/Brand.swift \
	       -o build/make-icon
	rm -rf build/AppIcon.iconset
	./build/make-icon build/AppIcon.iconset
	iconutil -c icns build/AppIcon.iconset -o $@

app: build/i3-mouse build/AppIcon.icns packaging/macos/Info.plist
	rm -rf $(APP)
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	sed 's/@VERSION@/$(VERSION)/g' packaging/macos/Info.plist > $(APP)/Contents/Info.plist
	cp build/i3-mouse $(APP)/Contents/MacOS/i3-mouse
	cp build/AppIcon.icns $(APP)/Contents/Resources/AppIcon.icns
	codesign $(SIGNFLAGS) --identifier local.i3mouse $(APP)
	@codesign -d -r- $(APP) 2>&1 | sed -n 's/^designated => /signed: /p'

install: app
	@# 0.1 ran from ~/Applications through a LaunchAgent, signed ad hoc: its
	@# permission entry can't match the new signature, so clear it once
	@if [ -e "$(HOME)/Applications/I3Mouse.app" ] || [ -e "$(HOME)/Library/LaunchAgents/local.i3mouse.plist" ]; then \
	    tccutil reset Accessibility local.i3mouse; fi
	-launchctl bootout gui/$$(id -u)/local.i3mouse 2>/dev/null
	rm -f "$(HOME)/Library/LaunchAgents/local.i3mouse.plist"
	rm -rf "$(HOME)/Applications/I3Mouse.app"
	-osascript -e 'tell application id "local.i3mouse" to quit' 2>/dev/null
	-pkill -x i3-mouse 2>/dev/null; sleep 0.5
	rm -rf "$(APPDIR)/i3-mouse.app"
	cp -R $(APP) "$(APPDIR)/i3-mouse.app"
	mkdir -p "$(PREFIX)/bin"
	ln -sf "$(APPDIR)/i3-mouse.app/Contents/MacOS/i3-mouse" "$(PREFIX)/bin/i3-mouse"
	open "$(APPDIR)/i3-mouse.app"
	@echo "Installed $(APPDIR)/i3-mouse.app. Open it from Spotlight any time."

uninstall:
	-"$(APPDIR)/i3-mouse.app/Contents/MacOS/i3-mouse" --uninstall 2>/dev/null
	-pkill -x i3-mouse 2>/dev/null
	rm -rf "$(APPDIR)/i3-mouse.app" "$(PREFIX)/bin/i3-mouse"

dmg: app
	rm -rf build/dmg build/i3-mouse-$(VERSION).dmg
	mkdir -p build/dmg
	cp -R $(APP) build/dmg/
	ln -s /Applications build/dmg/Applications
	hdiutil create -quiet -volname "i3-mouse $(VERSION)" -srcfolder build/dmg -fs HFS+ -format UDZO \
	        -o build/i3-mouse-$(VERSION).dmg
	codesign $(SIGNFLAGS) --identifier local.i3mouse.dmg build/i3-mouse-$(VERSION).dmg
	@echo "build/i3-mouse-$(VERSION).dmg"

release: dmg
	scripts/release.sh

shots: build/i3-mouse build/AppIcon.icns
	./build/i3-mouse --render-ui build/shots
	mkdir -p docs/images
	cp build/AppIcon.iconset/icon_256x256@2x.png docs/images/icon.png
	cp build/shots/settings-general-dark.png build/shots/settings-appearance-light.png \
	   build/shots/help-light.png build/shots/welcome-light.png build/shots/cheatsheet-normal-dark.png docs/images/

else ifeq ($(UNAME),Linux)
# ---------------------------------------------------------------- Linux (X11)
X11_PKGS := x11 xtst xrandr xrender xft xext xi
PLATFORM_LIBS := $(shell pkg-config --libs $(X11_PKGS)) -lm
PLATFORM_CFLAGS := $(CFLAGS) -D_GNU_SOURCE $(shell pkg-config --cflags $(X11_PKGS))

build/i3-mouse: src/main.c $(CORE) src/x11/x11.c src/*.h build/default_config.o | build
	$(CC) $(CFLAGS) -c src/keys.c -o build/keys.o
	$(CC) $(CFLAGS) -c src/config.c -o build/config.o
	$(CC) $(CFLAGS) -c src/engine.c -o build/engine.o
	$(CC) $(CFLAGS) -c src/main.c -o build/main.o
	$(CC) $(CFLAGS) -c src/selftest.c -o build/selftest.o
	$(CC) $(PLATFORM_CFLAGS) -c src/x11/x11.c -o build/platform.o
	$(CC) build/keys.o build/config.o build/engine.o build/main.o build/selftest.o build/default_config.o \
	      build/platform.o $(PLATFORM_LIBS) -o $@
endif
