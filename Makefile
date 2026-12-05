CC = gcc
CFLAGS = -O2 -Wall $(shell pkg-config --cflags gtk+-3.0 gio-unix-2.0)
LDFLAGS = $(shell pkg-config --libs gtk+-3.0 gio-unix-2.0)
TARGET = koma
PREFIX = /usr/local/bin

all: $(TARGET)

$(TARGET): koma.c
	$(CC) $(CFLAGS) koma.c -o $(TARGET) $(LDFLAGS)

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install uninstall clean