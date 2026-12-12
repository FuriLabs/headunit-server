CC = gcc

PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin

CFLAGS = $(shell pkg-config --cflags libheadunit glib-2.0 gio-2.0 cairo sdl2 openh264) -Iinclude
LDFLAGS = $(shell pkg-config --libs libheadunit glib-2.0 gio-2.0 cairo sdl2 openh264)

SOURCES = src/main.c src/shell.c src/session.c src/encoder.c src/preview.c src/usb.c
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

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(OBJECTS) $(TARGET)
