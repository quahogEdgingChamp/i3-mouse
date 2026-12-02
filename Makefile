# i3-mouse. `make` builds for this OS, `make test` runs the engine tests.

CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Isrc -Ibuild
PREFIX  ?= $(HOME)/.local

CORE    := src/keys.c src/config.c src/engine.c build/default_config.o
UNAME   := $(shell uname -s)

ifeq ($(UNAME),Darwin)
  PLATFORM_SRC := src/macos/macos.m
  PLATFORM_LIBS := -framework Cocoa -framework ApplicationServices -framework QuartzCore
  OBJCFLAGS := -fobjc-arc -Wall -Wextra -Wno-unused-parameter -Isrc -Ibuild -O2 -g
endif

.PHONY: all test clean app install uninstall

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
	$(CC) $(OBJCFLAGS) -c $(PLATFORM_SRC) -o build/platform.o
	$(CC) build/keys.o build/config.o build/engine.o build/main.o build/default_config.o \
	      build/platform.o $(PLATFORM_LIBS) -o $@

build/test_engine: tests/test_engine.c $(CORE) src/*.h | build
	$(CC) $(CFLAGS) -fsanitize=address,undefined tests/test_engine.c src/keys.c src/config.c \
	      src/engine.c src/default_config.c -lm -o $@

test: build/test_engine
	./build/test_engine

clean:
	rm -rf build
