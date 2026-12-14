CC = gcc

PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin

CFLAGS = $(shell pkg-config --cflags libheadunit glib-2.0 gio-2.0 gweather4 libgeoclue-2.0 libecal-2.0 json-glib-1.0 cairo gdk-pixbuf-2.0 libcurl sdl2 openh264) -Iinclude
LDFLAGS = $(shell pkg-config --libs libheadunit glib-2.0 gio-2.0 gweather4 libgeoclue-2.0 libecal-2.0 json-glib-1.0 cairo gdk-pixbuf-2.0 libcurl sdl2 openh264)

SOURCES = $(wildcard src/daemon/*.c src/applet/*.c)
OBJECTS = $(SOURCES:.c=.o)
HEADERS = $(wildcard include/*.h)

TARGET = headunit-server

.PHONY: all clean install uninstall

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) -o $@ $^ $(LDFLAGS)

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

install: all
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -Dm644 data/io.furios.HeadunitServer.desktop $(DESTDIR)$(PREFIX)/share/applications/io.furios.HeadunitServer.desktop

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/share/applications/io.furios.HeadunitServer.desktop
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(OBJECTS) $(TARGET)
