# RehamPrism Makefile
# Builds the GTK4 wallpaper launcher with theme color sync.

PREFIX ?= /usr/local
BINDIR  ?= $(PREFIX)/bin
APPDIR  ?= $(PREFIX)/share/applications
ICONDIR ?= $(PREFIX)/share/pixmaps

CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE
LDFLAGS ?= -lm

# Allow building to a custom directory (used by install.sh).
BUILD_DIR ?= .

GTK_CFLAGS   := $(shell pkg-config --cflags gtk4)
GTK_LIBS     := $(shell pkg-config --libs gtk4)

LAYER_CFLAGS := $(shell pkg-config --cflags gtk4-layer-shell-0 2>/dev/null || echo "")
LAYER_LIBS   := $(shell pkg-config --libs gtk4-layer-shell-0 2>/dev/null || echo "")

ifeq ($(LAYER_CFLAGS),)
  HAVE_LAYER_SHELL := 0
else
  HAVE_LAYER_SHELL := 1
endif

CFLAGS += -DHAVE_LAYER_SHELL=$(HAVE_LAYER_SHELL)

SRC = rehamprism.c
BIN = $(BUILD_DIR)/rehamprism

.PHONY: all clean install uninstall

all: $(BIN)

$(BIN): $(SRC)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) $(LAYER_CFLAGS) $(SRC) -o $(BIN) $(GTK_LIBS) $(LAYER_LIBS) $(LDFLAGS)

install: $(BIN)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(APPDIR) $(DESTDIR)$(ICONDIR)
	install -m755 $(BIN) $(DESTDIR)$(BINDIR)/$(BIN)
	sed "s|^Exec=.*|Exec=$(DESTDIR)$(BINDIR)/$(BIN)|" dev.reham.prism.desktop > $(DESTDIR)$(APPDIR)/dev.reham.prism.desktop
	install -m644 dev.reham.prism.desktop $(DESTDIR)$(APPDIR)/dev.reham.prism.desktop
	install -m644 rehamprism.png $(DESTDIR)$(ICONDIR)/rehamprism.png
	@if command -v update-desktop-database >/dev/null 2>&1; then \
		update-desktop-database $(DESTDIR)$(APPDIR) >/dev/null 2>&1 || true; \
	fi
	@if command -v gtk-update-icon-cache >/dev/null 2>&1; then \
		gtk-update-icon-cache -f -t $(DESTDIR)$(PREFIX)/share/icons/hicolor >/dev/null 2>&1 || true; \
	fi
	@echo "RehamPrism installed to $(DESTDIR)$(BINDIR)/$(BIN)"

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(BIN)
	rm -f $(DESTDIR)$(APPDIR)/dev.reham.prism.desktop
	rm -f $(DESTDIR)$(ICONDIR)/rehamprism.png
	@if command -v update-desktop-database >/dev/null 2>&1; then \
		update-desktop-database $(DESTDIR)$(APPDIR) >/dev/null 2>&1 || true; \
	fi
	@echo "RehamPrism uninstalled."

clean:
	rm -f $(BIN)
