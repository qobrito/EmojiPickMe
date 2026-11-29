# emoji-pick-me — plain C, no toolkit.
#
#   make              build ./emoji-pick-me
#   make install      install into ~/.local/bin (PREFIX=... to change)
#   make clean

CC      ?= cc
PREFIX  ?= $(HOME)/.local
PKGS    := wayland-client wayland-egl wayland-cursor egl glesv2 xkbcommon zlib
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wno-unused-parameter -Ibuild \
           $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(shell pkg-config --libs $(PKGS)) -lm

PROTOCOLS := protocol/xdg-shell.xml protocol/wlr-layer-shell-unstable-v1.xml
PROTO_H   := $(patsubst protocol/%.xml,build/%-client-protocol.h,$(PROTOCOLS))
PROTO_C   := $(patsubst protocol/%.xml,build/%-protocol.c,$(PROTOCOLS))

SRC  := $(wildcard src/*.c)
OBJ  := $(patsubst src/%.c,build/%.o,$(SRC)) $(PROTO_C:.c=.o)

emoji-pick-me: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c $(PROTO_H) $(wildcard src/*.h) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

build/%-protocol.o: build/%-protocol.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

build/%-client-protocol.h: protocol/%.xml | build
	wayland-scanner client-header $< $@

build/%-protocol.c: protocol/%.xml | build
	wayland-scanner private-code $< $@

build:
	mkdir -p build

install: emoji-pick-me
	install -Dm755 emoji-pick-me $(DESTDIR)$(PREFIX)/bin/emoji-pick-me

clean:
	rm -rf build emoji-pick-me

.PHONY: install clean
.SECONDARY: $(PROTO_C) $(PROTO_H)
