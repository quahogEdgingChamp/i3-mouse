# i3-mouse
#   make            build the program for this OS
#   make test       engine tests (AddressSanitizer + UBSan)
#   make UI=0       Linux: without GTK, no tray icon or windows
#   make install    Linux: into PREFIX (~/.local), with the desktop file and icons
#   make dist       build/i3-mouse-VERSION.tar.gz, the source of HEAD
#   make rpm        Linux: build/i3-mouse-VERSION-1.fcNN.x86_64.rpm (and make dist), signed
#   make sign       Linux: the RPM's .sig for the in-app updater (key: RELEASE_KEY)
#   make app        macOS: build/i3-mouse.app, signed
#   make install    macOS: copy the app to /Applications and open it
#   make dmg        macOS: build/i3-mouse-VERSION.dmg
#   make release    macOS: the DMG, the tarball and any build/i3-mouse-VERSION-*.rpm or -x64.exe (.sig) as a
#                   release on the git remote (Forgejo/Gitea), copied to its GitHub mirror
#   make            Windows: build/i3-mouse.exe, with a MinGW-w64 GCC such as w64devkit
#   make install    Windows: into %LOCALAPPDATA%\\Programs\\i3-mouse, with a Start menu entry
#   make exe        Windows: build/i3-mouse-VERSION-x64.exe for a release, signed (make sign)
#   make test-input Linux (in a private desktop), Windows: presses real keys and checks what arrives
#   make shots      render every window; copy the README images into docs/images (Linux: docs/images/linux,
#                   Windows: docs/images/windows)

CC      ?= cc
# CFLAGS may come from the command line (an RPM passes its own); override keeps
# the flags this build can't do without
CFLAGS  ?= -O2 -g
override CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Isrc -Ibuild
PREFIX  ?= $(HOME)/.local
VERSION := $(shell sed -n 's/^\#define I3M_VERSION "\(.*\)"/\1/p' src/version.h)

CORE    := src/keys.c src/config.c src/engine.c src/selftest.c src/update.c
UNAME   := $(shell uname -s)

# glibc hides POSIX and XSI names (strtok_r, M_SQRT1_2) under strict -std=c11;
# macOS shows them by default
ifeq ($(UNAME),Linux)
override CFLAGS += -D_DEFAULT_SOURCE
endif

# "Windows_NT" from the uname of w64devkit, "MINGW64_NT-..." from that of MSYS2 and Git
WINDOWS := $(if $(filter Windows_NT MINGW% MSYS% UCRT% CLANG%,$(UNAME)),1)
ifeq ($(WINDOWS),1)
EXE := .exe
# the same names again, and printf as C99 has it
override CFLAGS += -D_USE_MATH_DEFINES -D__USE_MINGW_ANSI_STDIO=1
# MinGW GCC has no sanitizer runtimes; undefined behaviour can trap without one
SANITIZE ?= -fsanitize=undefined -fsanitize-trap=undefined
endif

.PHONY: all test clean app install uninstall dmg release shots icons dist rpm sign exe test-input

all: build/i3-mouse$(EXE)

build:
	mkdir -p build

build/default_conf.inc: config/default.conf | build
	cd config && xxd -i default.conf > ../$@

build/default_config.o: src/default_config.c build/default_conf.inc
	$(CC) $(CFLAGS) $(ARCHFLAGS) -c $< -o $@

# SANITIZE= runs the tests without the sanitizer runtimes (Fedora: libasan, libubsan)
SANITIZE ?= -fsanitize=address,undefined

TESTS := build/test_engine$(EXE) build/test_update$(EXE)

build/test_engine$(EXE): tests/test_engine.c $(CORE) src/*.h build/default_conf.inc | build
	$(CC) $(CFLAGS) $(SANITIZE) tests/test_engine.c src/keys.c src/config.c \
	      src/engine.c src/default_config.c -lm -o $@

build/test_update$(EXE): tests/test_update.c src/update.c src/update.h | build
	$(CC) $(CFLAGS) $(SANITIZE) tests/test_update.c src/update.c -o $@

ifneq ($(filter Linux,$(UNAME))$(WINDOWS),)
ifneq ($(wildcard tests/test_describe.c),)
TESTS += build/test_describe$(EXE)
build/test_describe$(EXE): tests/test_describe.c src/linux/describe.c src/linux/describe.h $(CORE) src/*.h \
                     build/default_conf.inc | build
	$(CC) $(CFLAGS) $(SANITIZE) tests/test_describe.c src/linux/describe.c src/keys.c src/config.c \
	      src/default_config.c -lm -o $@
endif
endif

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

clean:
	rm -rf build

# ---- the source of HEAD as a tarball, for a release (and make rpm)
dist: | build
	git archive --format=tar.gz --prefix=i3-mouse-$(VERSION)/ -o build/i3-mouse-$(VERSION).tar.gz HEAD
	@echo "build/i3-mouse-$(VERSION).tar.gz"

ifeq ($(UNAME),Darwin)
# ---------------------------------------------------------------- macOS
MACOS_MIN := 14.0
ARCH      ?= $(shell uname -m)
TARGET    := $(ARCH)-apple-macos$(MACOS_MIN)
ARCHFLAGS := -target $(TARGET)
SWIFT_SRC := $(wildcard src/macos/ui/*.swift)
FRAMEWORKS := -framework Cocoa -framework ApplicationServices -framework QuartzCore -framework Carbon \
              -framework IOKit -framework ServiceManagement -framework SwiftUI
OBJS := build/keys.o build/config.o build/engine.o build/main.o build/selftest.o build/update.o \
        build/default_config.o build/macos.o build/ui.o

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

release: dmg dist
	scripts/release.sh $(wildcard build/i3-mouse-$(VERSION)-*.rpm build/i3-mouse-$(VERSION)-*.rpm.sig \
	    build/i3-mouse-$(VERSION)-x64.exe build/i3-mouse-$(VERSION)-x64.exe.sig)

shots: build/i3-mouse build/AppIcon.icns
	./build/i3-mouse --render-ui build/shots
	mkdir -p docs/images
	cp build/AppIcon.iconset/icon_256x256@2x.png docs/images/icon.png
	cp build/shots/settings-general-dark.png build/shots/settings-appearance-light.png \
	   build/shots/help-light.png build/shots/welcome-light.png build/shots/cheatsheet-normal-dark.png docs/images/

else ifeq ($(UNAME),Linux)
# ---------------------------------------------------------------- Linux (X11)
# UI=1: the GTK 4 / libadwaita app with a tray icon and windows (src/linux/ui).
# UI=0: the same backend without GTK (src/linux/ui_headless.c).
UI        ?= 1
LINUX_PKGS := x11 xtst xi xrandr xext xfixes xrender xcb xcb-screensaver cairo cairo-xlib pangocairo gio-2.0 \
              gio-unix-2.0
ifeq ($(UI),1)
LINUX_PKGS += gtk4 libadwaita-1
endif
# -isystem: warnings in the libraries' own headers are not ours to fix
LINUX_CFLAGS := -D_GNU_SOURCE $(patsubst -I%,-isystem %,$(shell pkg-config --cflags $(LINUX_PKGS) 2>/dev/null))
LINUX_LIBS   := -Wl,--as-needed $(shell pkg-config --libs $(LINUX_PKGS) 2>/dev/null) -lm

LINUX_SRC := $(filter-out src/linux/ui_headless.c,$(wildcard src/linux/*.c))
ifeq ($(UI),1)
LINUX_SRC += $(wildcard src/linux/ui/*.c)
else
LINUX_SRC += src/linux/ui_headless.c
endif
OBJDIR := build/obj$(if $(filter 1,$(UI)),,-headless)
OBJS   := $(patsubst src/%.c,$(OBJDIR)/%.o,$(CORE) src/main.c $(LINUX_SRC)) $(OBJDIR)/default_config.o
HDRS   := $(wildcard src/*.h src/linux/*.h src/linux/ui/*.h)

# icons, CSS and other files the UI loads from a GResource, when it has them
GRESOURCE := $(if $(filter 1,$(UI)),$(wildcard src/linux/ui/resources/i3-mouse.gresource.xml))
ifneq ($(GRESOURCE),)
OBJS += $(OBJDIR)/resources.o
$(OBJDIR)/resources.c: $(GRESOURCE) $(shell glib-compile-resources --generate-dependencies \
                         --sourcedir=src/linux/ui/resources $(GRESOURCE)) | build
	@mkdir -p $(dir $@)
	glib-compile-resources --sourcedir=src/linux/ui/resources --generate-source --target=$@ $<
$(OBJDIR)/resources.o: $(OBJDIR)/resources.c
	$(CC) $(CFLAGS) $(LINUX_CFLAGS) -Wno-overlength-strings -c $< -o $@
endif

# names what is missing instead of failing deep in the compiler
.PHONY: deps
deps:
	@pkg-config --exists $(LINUX_PKGS) || { \
	    echo "Missing development files for: $$(pkg-config --short-errors --print-errors --exists $(LINUX_PKGS) 2>&1 | \
	          grep -o "'[^']*'" | tr -d "'" | sort -u | tr '\n' ' ')"; \
	    echo "  Fedora:        sudo dnf install gtk4-devel libadwaita-devel libX11-devel libXtst-devel libXi-devel \\"; \
	    echo "                     libXrandr-devel libXext-devel libXfixes-devel libXrender-devel libxcb-devel \\"; \
	    echo "                     cairo-devel pango-devel"; \
	    echo "  Debian/Ubuntu: sudo apt install libgtk-4-dev libadwaita-1-dev libx11-dev libxtst-dev libxi-dev \\"; \
	    echo "                     libxrandr-dev libxext-dev libxfixes-dev libxrender-dev libxcb1-dev \\"; \
	    echo "                     libxcb-screensaver0-dev libcairo2-dev libpango1.0-dev"; \
	    echo "  Or build without the windows and tray icon: make UI=0"; exit 1; }

# a copy built here updates itself from here (src/linux/ui/updater.c)
$(OBJDIR)/linux/ui/updater.o: LINUX_CFLAGS += -DI3M_SOURCE_DIR='"$(CURDIR)"'

$(OBJDIR)/%.o: src/%.c $(HDRS) build/default_conf.inc | build deps
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LINUX_CFLAGS) -c $< -o $@

# UI=0 and UI=1 link the same file: relink whenever the choice changes
build/ui-$(UI).stamp: | build
	rm -f build/ui-*.stamp
	touch $@

build/i3-mouse: $(OBJS) build/ui-$(UI).stamp
	$(CC) $(LDFLAGS) $(OBJS) $(LINUX_LIBS) -o $@

# ---- icons, from the same drawing the app uses
DRAW_PKGS := cairo pangocairo
build/make-icons: packaging/linux/make-icons.c src/linux/draw.c src/linux/describe.c $(CORE) $(HDRS) \
                  build/default_conf.inc | build
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(patsubst -I%,-isystem %,$(shell pkg-config --cflags $(DRAW_PKGS))) \
	      packaging/linux/make-icons.c src/linux/draw.c src/linux/describe.c src/keys.c src/config.c \
	      src/default_config.c $(shell pkg-config --libs $(DRAW_PKGS)) -lm -o $@

build/icons/.done: build/make-icons
	rm -rf build/icons
	./build/make-icons build/icons
	touch $@

icons: build/icons/.done

# ---- install: PREFIX=~/.local by default (no root needed); PREFIX=/usr for packages
BINDIR  := $(PREFIX)/bin
DATADIR := $(PREFIX)/share
DEST    := $(DESTDIR)

install: build/i3-mouse build/icons/.done
	install -Dm755 build/i3-mouse "$(DEST)$(BINDIR)/i3-mouse"
	@# an absolute Exec works whether or not BINDIR is on PATH
	sed 's|^Exec=i3-mouse|Exec=$(BINDIR)/i3-mouse|' packaging/linux/local.i3mouse.desktop > build/local.i3mouse.desktop
	install -Dm644 build/local.i3mouse.desktop "$(DEST)$(DATADIR)/applications/local.i3mouse.desktop"
	install -Dm644 packaging/linux/local.i3mouse.metainfo.xml "$(DEST)$(DATADIR)/metainfo/local.i3mouse.metainfo.xml"
	cd build/icons && find hicolor -type f -name 'local.i3mouse*' \
	    -exec install -Dm644 {} "$(DEST)$(DATADIR)/icons/{}" \;
ifeq ($(DESTDIR),)
	-gtk-update-icon-cache -qtf "$(DATADIR)/icons/hicolor" 2>/dev/null
	-update-desktop-database -q "$(DATADIR)/applications" 2>/dev/null
	@# a copy that runs is the old build: start the new one in its place
	@if "$(BINDIR)/i3-mouse" --quit 2>/dev/null; then sleep 0.5; setsid -f "$(BINDIR)/i3-mouse" >/dev/null 2>&1; \
	    echo "Restarted i3-mouse."; fi
	@echo "Installed $(BINDIR)/i3-mouse. Open i3-mouse from your app launcher, or run i3-mouse."
endif

uninstall:
	-"$(BINDIR)/i3-mouse" --quit 2>/dev/null
	rm -f "$(DEST)$(BINDIR)/i3-mouse" "$(DEST)$(DATADIR)/applications/local.i3mouse.desktop" \
	      "$(DEST)$(DATADIR)/metainfo/local.i3mouse.metainfo.xml"
	find "$(DEST)$(DATADIR)/icons/hicolor" -name 'local.i3mouse*' -delete 2>/dev/null; true
ifeq ($(DESTDIR),)
	@# the login entry belongs to this user's install; the config stays
	rm -f "$${XDG_CONFIG_HOME:-$(HOME)/.config}/autostart/local.i3mouse.desktop"
	-gtk-update-icon-cache -qtf "$(DATADIR)/icons/hicolor" 2>/dev/null
	-update-desktop-database -q "$(DATADIR)/applications" 2>/dev/null
endif

# ---- every window as PNG, light and dark, rendered in a private X server
# (scripts/x11-sandbox.sh), and the README's pictures copied from them
shots: build/i3-mouse
	rm -rf build/shots
	scripts/x11-sandbox.sh -d :89 -- ./build/i3-mouse --render-ui build/shots
	mkdir -p docs/images/linux
	cp build/shots/settings-general-dark.png build/shots/settings-appearance-light.png \
	   build/shots/help-light.png build/shots/welcome-light.png build/shots/cheatsheet-normal-dark.png \
	   docs/images/linux/

# ---- real keys, to windows of the test's own, in a private X server
INPUT_PKGS := x11 xtst xi
build/test_grabs: tests/test_grabs.c | build
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(INPUT_PKGS)) $< $(shell pkg-config --libs $(INPUT_PKGS)) -o $@

test-input: build/i3-mouse build/test_grabs
	scripts/x11-sandbox.sh -d :88 -- ./build/test_grabs build/i3-mouse

# ---- a Fedora RPM, built from make dist's tarball
rpm: dist
	rm -rf build/rpm
	mkdir -p build/rpm/SOURCES build/rpm/SPECS
	cp build/i3-mouse-$(VERSION).tar.gz build/rpm/SOURCES/
	sed -e 's/@VERSION@/$(VERSION)/g' -e "s/@DATE@/$$(LC_ALL=C date '+%a %b %d %Y')/" \
	    packaging/linux/i3-mouse.spec.in > build/rpm/SPECS/i3-mouse.spec
	rpmbuild -bb --define "_topdir $(CURDIR)/build/rpm" build/rpm/SPECS/i3-mouse.spec
	cp build/rpm/RPMS/*/i3-mouse-$(VERSION)-*.rpm build/
	@ls build/i3-mouse-$(VERSION)-*.rpm
	@if [ -f "$(RELEASE_KEY)" ]; then $(MAKE) --no-print-directory sign; \
	 else echo "no $(RELEASE_KEY): not signed, so the in-app updater won't install it (make sign)"; fi

# ---- signatures the in-app updater checks before it installs an RPM
# (src/linux/ui/updater.c holds the public key). A build in a container has
# no key: run make sign on the host afterwards.
RELEASE_KEY ?= $(HOME)/.ssh/i3-mouse-release
sign:
	@for f in build/i3-mouse-$(VERSION)-*.rpm; do \
	    rm -f "$$f.sig"; ssh-keygen -Y sign -q -f "$(RELEASE_KEY)" -n i3-mouse-update "$$f" && echo "$$f.sig"; \
	done

else ifeq ($(WINDOWS),1)
# ---------------------------------------------------------------- Windows
# A MinGW-w64 GCC with make, sh and xxd: w64devkit has all of them in one folder,
# MSYS2 as packages. Nothing else is needed; every library comes with Windows.
WINDRES  ?= windres
WIN_LIBS := -lgdiplus -lgdi32 -luser32 -lshell32 -ladvapi32 -lole32 -loleaut32 -luuid -lcomctl32 -lcomdlg32 \
            -ldwmapi -lshcore -lwtsapi32 -lwinhttp -lversion -loleacc -lm
# describe.c, keys and bindings in words, is shared with the Linux app
WIN_SRC  := $(wildcard src/windows/*.c src/windows/ui/*.c) src/linux/describe.c
WIN_DIR  := build/windows
OBJS     := $(patsubst src/%.c,$(WIN_DIR)/%.o,$(CORE) src/main.c src/default_config.c $(WIN_SRC)) $(WIN_DIR)/resources.o
HDRS     := $(wildcard src/*.h src/windows/*.h src/windows/ui/*.h) src/linux/describe.h

$(WIN_DIR)/%.o: src/%.c $(HDRS) build/default_conf.inc | build
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(WIN_DIR)/make-icon.exe: packaging/windows/make-icon.c $(WIN_DIR)/windows/draw.o $(WIN_DIR)/linux/describe.o \
                          $(WIN_DIR)/keys.o $(WIN_DIR)/config.o
	$(CC) $(CFLAGS) $^ -lgdiplus -lgdi32 -luser32 -lm -static -o $@

$(WIN_DIR)/i3-mouse.ico: $(WIN_DIR)/make-icon.exe
	./$< $@

$(WIN_DIR)/i3-mouse.manifest: packaging/windows/i3-mouse.manifest src/version.h | build
	@mkdir -p $(dir $@)
	sed 's/@VERSION@/$(VERSION)/' $< > $@

COMMA := ,
$(WIN_DIR)/resources.o: packaging/windows/i3-mouse.rc $(WIN_DIR)/i3-mouse.ico $(WIN_DIR)/i3-mouse.manifest
	$(WINDRES) -DVERSION='\"$(VERSION)\"' -DVERSION_COMMAS=$(subst .,$(COMMA),$(VERSION)),0 $< -o $@

# a program without a console window; it writes to the terminal it is started from (app_console)
build/i3-mouse.exe: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(WIN_LIBS) -mwindows -static -o $@

# an old copy that runs is asked to quit, and the new one starts in its place
install: build/i3-mouse.exe
	./build/i3-mouse.exe --install

uninstall: build/i3-mouse.exe
	./build/i3-mouse.exe --uninstall

shots: build/i3-mouse.exe
	rm -rf build/shots
	./build/i3-mouse.exe --render-ui build/shots
	mkdir -p docs/images/windows
	cp build/shots/settings-general-dark.png build/shots/settings-appearance-light.png \
	   build/shots/help-light.png build/shots/welcome-light.png build/shots/cheatsheet-normal-dark.png \
	   docs/images/windows/

# ---- real keys, to a window of the test's own: takes the desktop for a few seconds
build/test_input.exe: tests/test_input.c | build
	$(CC) $(CFLAGS) tests/test_input.c -luser32 -lgdi32 -static -o $@

test-input: build/i3-mouse.exe build/test_input.exe
	./build/test_input.exe build/i3-mouse.exe

# ---- the program for a release, without debugging symbols, and its signature,
# which the in-app updater checks (src/windows/ui/updater.c)
RELEASE_KEY ?= $(HOME)/.ssh/i3-mouse-release
RELEASE_EXE := build/i3-mouse-$(VERSION)-x64.exe

exe: build/i3-mouse.exe
	strip -o $(RELEASE_EXE) $<
	@echo "$(RELEASE_EXE)"
	@if [ -f "$(RELEASE_KEY)" ]; then $(MAKE) --no-print-directory sign; \
	 else echo "no $(RELEASE_KEY): not signed, so the in-app updater won't install it (make sign)"; fi

sign:
	rm -f $(RELEASE_EXE).sig
	ssh-keygen -Y sign -q -f "$(RELEASE_KEY)" -n i3-mouse-update $(RELEASE_EXE) && echo "$(RELEASE_EXE).sig"
endif
