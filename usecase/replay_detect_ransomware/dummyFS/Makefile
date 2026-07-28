# PREFIX is environment variable, but if it is not set, then set default value
ifeq ($(PREFIX),)
    PREFIX := /usr/local
endif

BINARIES=$(patsubst %.c,bin/%,$(wildcard *.c))

all: $(BINARIES)

bin:
	mkdir bin

$(BINARIES): bin/%: %.c bin
	gcc -Wall -D_FILE_OFFSET_BITS=64 $< `pkg-config fuse --cflags --libs` -o $@

install: $(BINARIES)
	mkdir -p $(PREFIX)/bin
	cp bin/* $(PREFIX)/bin/

clean:
	rm $(BINARIES)
	rmdir bin
