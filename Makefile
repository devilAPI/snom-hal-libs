CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -fPIC
TARGET := $(shell $(CC) -dumpmachine 2>/dev/null)
ifneq (,$(findstring arm,$(TARGET)))
# glibc 2.34+ on 32-bit ARM redirects ioctl() to __ioctl_time64.  The phones
# have 32-bit time_t and glibc 2.19, so ask for the old ABI explicitly.
CPPFLAGS += -D_TIME_BITS=32 -D_FILE_OFFSET_BITS=32
endif
CPPFLAGS += -Iinclude
LDFLAGS ?=
LDLIBS  ?=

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
