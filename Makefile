CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -fPIC
CPPFLAGS += -Iinclude
LDFLAGS ?=
LDLIBS  ?= -pthread

all: libhalaudio.so libamxr.so

libhalaudio.so: src/halaudio.c include/snom_hal_abi.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -shared -Wl,-soname,libhalaudio.so \
		-o $@ src/halaudio.c $(LDFLAGS) $(LDLIBS)

libamxr.so: src/amxr.c include/snom_hal_abi.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -shared -Wl,-soname,libamxr.so \
		-o $@ src/amxr.c $(LDFLAGS) $(LDLIBS)

tests/test_amxr: tests/test_amxr.c libamxr.so
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_amxr.c \
		-L. -lamxr -Wl,-rpath,'$$ORIGIN' $(LDLIBS)

tests/test_abi: tests/test_abi.c libhalaudio.so
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_abi.c \
		-L. -lhalaudio -Wl,-rpath,'$$ORIGIN' $(LDLIBS)

test: tests/test_amxr tests/test_abi
	LD_LIBRARY_PATH=. ./tests/test_abi
	LD_LIBRARY_PATH=. ./tests/test_amxr

abi-check:
	./tests/compare-abi.sh

install:
	install -d $(DESTDIR)/lib
	install -m 755 libhalaudio.so libamxr.so $(DESTDIR)/lib/

clean:
	rm -f libhalaudio.so libamxr.so tests/test_amxr tests/test_abi

.PHONY: all test abi-check install clean
