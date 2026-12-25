# Use a Linux AArch64 SDK with target-compatible glibc headers and libraries.
CFLAGS ?= -O2 -Wall -Wextra
COMMON = $(CC) $(CPPFLAGS) $(CFLAGS) -std=gnu11
PROGRAMS = carplay-receiver.so carplay-sender carplay-supervisor
WORKER = handover.c wheel.c rsi.c
RSI_LIBS ?= -l:libcurl.so.4 -l:libjson-c.so.2

.PHONY: all stage clean
all: $(PROGRAMS)

carplay-receiver.so: receiver.c carplay.h
	$(COMMON) -fPIC -fvisibility=hidden -shared -Wl,-z,defs -o $@ $< $(LDFLAGS) $(LDLIBS) -l:libdl.so.2

carplay-sender: sender.c carplay.h
	$(COMMON) -o $@ $< $(LDFLAGS) $(LDLIBS)

carplay-supervisor: supervisor.c $(WORKER) carplay.h settings.h handover.h rsi.h
	$(COMMON) -o $@ supervisor.c $(WORKER) $(LDFLAGS) $(RSI_LIBS) $(LDLIBS)

# Stage once, in a writable PRE-packaging copy of system/cluster. The private
# release builder must generate the inner and outer manifests after staging.
stage: all
	test -n "$(CLUSTER)" && test -f "$(CLUSTER)/boot-register.sh" && test ! -e "$(CLUSTER)/boot-register-map.sh"
	install -m 755 carplay-supervisor carplay-sender "$(CLUSTER)/"
	install -m 644 carplay-receiver.so activate.py "$(CLUSTER)/"
	mv "$(CLUSTER)/boot-register.sh" "$(CLUSTER)/boot-register-map.sh"
	install -m 755 boot-register.sh "$(CLUSTER)/"

clean:
	rm -f $(PROGRAMS)
