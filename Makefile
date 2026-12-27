CC = gcc

PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
SCHEMADIR ?= $(PREFIX)/share/glib-2.0/schemas
SCHEMA = io.furios.headunit.gschema.xml

CFLAGS = $(shell pkg-config --cflags libheadunit liborganicmaps glib-2.0 gio-2.0 gweather4 libgeoclue-2.0 libecal-2.0 json-glib-1.0 cairo pangocairo gdk-pixbuf-2.0 libcurl libwebp sdl2 openh264 libpulse libpulse-mainloop-glib) -Iinclude
LDFLAGS = $(shell pkg-config --libs libheadunit liborganicmaps glib-2.0 gio-2.0 gweather4 libgeoclue-2.0 libecal-2.0 json-glib-1.0 cairo pangocairo gdk-pixbuf-2.0 libcurl libwebp sdl2 openh264 libpulse libpulse-mainloop-glib) -lm

SOURCES = $(wildcard src/daemon/*.c src/applet/*.c)
OBJECTS = $(SOURCES:.c=.o)
HEADERS = $(wildcard include/*.h)

TARGET = headunit-server
VERSION ?= $(shell git describe --tags --always 2>/dev/null || echo development)

src/applet/settings.o: CFLAGS += '-DHEADUNIT_VERSION="$(VERSION)"'

.PHONY: all clean install uninstall

all: $(TARGET)

data/gschemas.compiled: data/$(SCHEMA)
	glib-compile-schemas --strict data

$(TARGET): $(OBJECTS) | data/gschemas.compiled
	$(CC) -o $@ $^ $(LDFLAGS)

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

install: all
	install -Dm644 data/$(SCHEMA) $(DESTDIR)$(SCHEMADIR)/$(SCHEMA)
	@if [ -z "$(DESTDIR)" ]; then glib-compile-schemas $(SCHEMADIR); fi
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -Dm644 data/io.furios.HeadunitServer.desktop $(DESTDIR)$(PREFIX)/share/applications/io.furios.HeadunitServer.desktop

uninstall:
	rm -f $(DESTDIR)$(SCHEMADIR)/$(SCHEMA)
	@if [ -z "$(DESTDIR)" ]; then glib-compile-schemas $(SCHEMADIR); fi
	rm -f $(DESTDIR)$(PREFIX)/share/applications/io.furios.HeadunitServer.desktop
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(OBJECTS) $(TARGET) data/gschemas.compiled
