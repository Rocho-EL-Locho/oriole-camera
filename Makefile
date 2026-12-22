PREFIX ?= /usr
DESTDIR ?=
LIBDIR ?= $(PREFIX)/lib
UNITDIR = $(DESTDIR)$(LIBDIR)/systemd/system
NDK_CC ?= aarch64-linux-android30-clang

# The services and the C tools are bionic programs and are NOT built here: they are built with the
# Android NDK r27c and go into a private package together with Google's libraries (see README.md):
#   $(NDK_CC) -O2 -Wall -Wextra -Isrc -o gcam-ae-service src/gcam-ae-service.c
#   $(NDK_CC) -O2 -Wall -Wextra -Isrc -o pdaf-service src/pdaf-service.c
#   sh tools/stubs.sh $(NDK_CC) pdaf-stubs

.PHONY: install check

install:
	for u in gcam-ae.socket gcam-ae.service pdaf.socket pdaf.service; do \
		install -Dm644 systemd/$$u $(UNITDIR)/$$u; \
	done
	install -Dm644 config/90-oriole-camera.gschema.override \
		$(DESTDIR)$(PREFIX)/share/glib-2.0/schemas/90-oriole-camera.gschema.override
	mkdir -p $(UNITDIR)/sockets.target.wants
	ln -sf ../gcam-ae.socket $(UNITDIR)/sockets.target.wants/gcam-ae.socket
	ln -sf ../pdaf.socket $(UNITDIR)/sockets.target.wants/pdaf.socket

# Syntax check on the host (glibc needs _GNU_SOURCE for accept4(); bionic declares it by default).
check:
	for f in src/*.c tools/*.c; do gcc -fsyntax-only -Wall -Wextra -D_GNU_SOURCE -Isrc $$f || exit 1; done
	sh -n tools/stubs.sh
	python3 -m py_compile tools/*.py
	find . -name __pycache__ -prune -exec rm -rf {} +
