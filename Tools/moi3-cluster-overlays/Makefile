CFLAGS ?= -O2 -Wall -Wextra -Werror
SOFLAGS = -std=c11 -D_GNU_SOURCE -fPIC -shared -nostartfiles -Wl,-z,defs,-z,now,-z,relro

all: cluster-overlays.so

cluster-overlays.so: cluster_overlays.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOFLAGS) -o $@ $<

.PHONY: all test
test:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	mkdir -p "$$tmp/tmp" "$$tmp/vw/moi3-hmi-trial"; \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOFLAGS) -DROOT=\"$$tmp\" -DCLUSTER_OVERLAYS_TEST cluster_overlays.c -o "$$tmp/filter.so"; \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOFLAGS) -DROOT=\"$$tmp\" cluster_overlays.c -o "$$tmp/prod.so"; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -DROOT=\"$$tmp\" test_cluster_overlays.c -o "$$tmp/check"; \
	LD_PRELOAD="$$tmp/filter.so" "$$tmp/check" unavailable; \
	mkdir -p "$$tmp/run/hmiplus-cluster-overlays"; \
	LD_PRELOAD="$$tmp/prod.so" "$$tmp/check" blocked; \
	LD_PRELOAD="$$tmp/filter.so" "$$tmp/check"
