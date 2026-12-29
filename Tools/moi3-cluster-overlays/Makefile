CFLAGS ?= -O2 -Wall -Wextra -Werror
SOFLAGS = -std=c11 -D_GNU_SOURCE -fPIC -shared -nostartfiles -Wl,-z,defs,-z,now,-z,relro

all: cluster-overlays.so

cluster-overlays.so: cluster_overlays.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOFLAGS) -o $@ $<

.PHONY: all test
test:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -DROOT=\"$$tmp\" cluster_overlays.c test_cluster_overlays.c -o "$$tmp/check"; \
	"$$tmp/check"
