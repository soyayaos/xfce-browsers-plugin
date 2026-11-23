# Browser Profiles — Xfce panel plugin
#
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Soya Yaos <hi@soyayaos.com>
#
#   make                  build libbrowser-profiles.so
#   make check            run unit tests
#   make install          install for the current user (~/.local), no root needed
#   make deploy           build, install and load the new version into the running panel
#   sudo make install PREFIX=/usr   install system-wide
#   make uninstall        take the plugin off the panel and remove installed files
#                         (profiles and their data stay)

NAME       := browser-profiles
APP_ID     := xfce4-browser-profiles
VERSION    := 0.1.0

PREFIX     ?= $(HOME)/.local
DESTDIR    ?=
PKG_CONFIG ?= pkg-config

PANEL_PKGS := libxfce4panel-2.0 gtk+-3.0
CORE_PKGS  := gio-2.0

# The panel looks for modules in <prefix><libdir relative to its own prefix>/xfce4/panel/plugins,
# e.g. ~/.local/lib/x86_64-linux-gnu/xfce4/panel/plugins for ~/.local/share/xfce4/panel/plugins.
PANEL_PREFIX := $(shell $(PKG_CONFIG) --variable=prefix libxfce4panel-2.0)
PANEL_LIBDIR := $(shell $(PKG_CONFIG) --variable=libdir libxfce4panel-2.0)
LIBDIR_REL   := $(patsubst $(PANEL_PREFIX)%,%,$(PANEL_LIBDIR))

MODULE_DIR  := $(DESTDIR)$(PREFIX)$(LIBDIR_REL)/xfce4/panel/plugins
DESKTOP_DIR := $(DESTDIR)$(PREFIX)/share/xfce4/panel/plugins
ICON_DIR    := $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps

CFLAGS  ?= -O2 -g
WARN    := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wmissing-prototypes
DEFS    := -DPACKAGE_VERSION=\"$(VERSION)\" -DG_LOG_DOMAIN=\"$(NAME)\"

MODULE      := lib$(NAME).so
CORE_SRC    := src/browsers.c src/profiles.c
PLUGIN_SRC  := $(CORE_SRC) src/settings.c src/plugin.c
HEADERS     := $(wildcard src/*.h)
TEST_BIN    := build/test-core

PANEL_TOOL  := sh tools/panel.sh

.PHONY: all check install deploy uninstall clean

all: $(MODULE)

$(MODULE): $(PLUGIN_SRC) $(HEADERS)
	$(CC) $(CFLAGS) $(WARN) $(DEFS) -std=gnu11 -fPIC -shared -fvisibility=hidden \
	  $(shell $(PKG_CONFIG) --cflags $(PANEL_PKGS)) \
	  -o $@ $(PLUGIN_SRC) \
	  $(LDFLAGS) -Wl,--no-undefined $(shell $(PKG_CONFIG) --libs $(PANEL_PKGS))

$(TEST_BIN): tests/test-core.c $(CORE_SRC) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) $(DEFS) -std=gnu11 -Isrc \
	  $(shell $(PKG_CONFIG) --cflags $(CORE_PKGS)) \
	  -o $@ tests/test-core.c $(CORE_SRC) \
	  $(LDFLAGS) $(shell $(PKG_CONFIG) --libs $(CORE_PKGS))

check: $(TEST_BIN)
	./$(TEST_BIN)

# The module is replaced by rename: a running panel keeps its mapped copy intact.
install: $(MODULE)
	install -Dm755 $(MODULE) $(MODULE_DIR)/.$(MODULE).new
	mv -f $(MODULE_DIR)/.$(MODULE).new $(MODULE_DIR)/$(MODULE)
	install -Dm644 data/$(NAME).desktop $(DESKTOP_DIR)/$(NAME).desktop
	install -Dm644 data/$(APP_ID).svg $(ICON_DIR)/$(APP_ID).svg
	@echo
	@echo "Installed. Restart the panel (xfce4-panel -r), then add"
	@echo "\"Browser Profiles\" via Panel > Panel Preferences > Items > +."

# Builds first, so a compile error leaves the working version on the panel.
# Plugin already on a panel: only its process restarts (the tray and other
# plugins stay); otherwise it is added after the system tray.
deploy: $(MODULE)
	@$(MAKE) --no-print-directory install >/dev/null
	@echo "installed $(MODULE_DIR)/$(MODULE)"
	@$(PANEL_TOOL) deploy $(NAME) $(MODULE_DIR)/$(MODULE)

uninstall:
	-@[ -n "$(DESTDIR)" ] || $(PANEL_TOOL) remove $(NAME)
	rm -f $(MODULE_DIR)/$(MODULE) $(DESKTOP_DIR)/$(NAME).desktop $(ICON_DIR)/$(APP_ID).svg

clean:
	rm -rf $(MODULE) build
