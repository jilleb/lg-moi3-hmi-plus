/* Run in a private working directory. Drive the actual supervisor, settings,
 * control files and journal with a virtual clock and simulated port owner. */
#define _GNU_SOURCE
#include <assert.h>
#include <pwd.h>
#include <time.h>
#include <unistd.h>

static long ms = 10000;
static int real_monitor;
static int tick(useconds_t usec);
static int clock_read(clockid_t id, struct timespec *ts)
{
    assert(id == CLOCK_MONOTONIC);
    *ts = (struct timespec){ms / 1000, ms % 1000 * 1000000};
    return 0;
}

#define CP_SETTINGS "."
#define CP_RUN "run"
#define clock_gettime clock_read
#define usleep tick
#define sleep(seconds) tick((seconds) * 1000000)
#define fork() (real_monitor ? fork() : (pid_t)-1)
#define getpwnam(name) getpwuid(getuid())
#define main supervisor_main
#include "../supervisor.c"
#undef main
#undef usleep

enum { PORT = 49501 };
static struct stream state = {.connected = 1};
static int native = 1, fail_restore, stale_ack, held, restores;
static struct endpoint live = {"ff14::2:4%lo", 42800};
static int fallback;
enum interruption { NONE, PROBE, PARK, BEFORE_BIND, BIND, NO_ACK };
static enum interruption interrupt;

static void snapshot(void)
{
    char text[160];
    int n = snprintf(text, sizeof(text), "conn=%d ready=%d bound=%d au=%lu out=%lu ms=%ld\n",
                     state.connected, state.ready, state.bound, state.au, state.out, ms);
    assert(!publish(STATE, text, n));
}

/* Acknowledge the supervisor's commands on the next simulated sender poll. */
static int tick(useconds_t usec)
{
    if (real_monitor) return usleep(usec);
    ms += usec / 1000;
    char command[128];
    if (read_text(CONTROL, command, sizeof(command))) return 0;
    if (!strcmp(command, "unbind")) state.bound = 0;
    else {
        assert(sscanf(command, "bind %d", &state.bound) == 1 && state.bound == PORT);
        if (interrupt == BIND || interrupt == NO_ACK) state.connected = 0;
    }
    if (interrupt == NO_ACK && !state.bound) return 0;
    state.ready = 0;
    if (!stale_ack) snapshot();
    return 0;
}

int wheel_main(void) { abort(); }
int cluster_endpoint(struct endpoint *out) { *out = live; return fallback; }
int cluster_port(void) { return native ? PORT : -1; }
int cluster_port_free(int port) { return port == PORT && !native && !state.bound && !held; }

int cluster_park(int port, int (*record)(const struct native_owner *))
{
    assert(native && port == PORT && access(PARKED, F_OK));
    struct native_owner owner = {PORT, 314, 510, "FF140000000000000000000000000204:A730"};
    if (interrupt == PROBE) {
        state.connected = 0;
        snapshot();
    }
    if (record(&owner)) return -1;
    native = 0;
    if (interrupt == PARK || interrupt == BEFORE_BIND) {
        state.connected = 0;
        snapshot();
        if (interrupt == PARK) return -1;
    }
    return 0;
}

int cluster_restore(const struct native_owner *owner)
{
    assert(cluster_port_free(owner->port) && !access(PARKED, F_OK));
    ++restores;
    if (fail_restore) return -1;
    native = 1;
    return 0;
}

static int step(int elapsed, int frames)
{
    ms += elapsed;
    state.au += frames;
    snapshot();
    return supervise(1, 1);
}

static void first_output(void)
{
    assert(state.bound == PORT && !native && !active);
    state.ready = 1;
    ++state.out;
    assert(!step(200, 1) && active);
}

/* Exercise replacement with actual monitor processes; no UDP bind is needed. */
static void change_destination(const char *mode)
{
    real_monitor = 1;
    assert(!monitor(1));
    pid_t previous = sender;
    if (!strcmp(mode, "port")) live.port++;
    else if (!strcmp(mode, "interface")) strcpy(live.dst, "ff14::2:4%eth0.5");
    else strcpy(live.dst, "ff14::2:5%lo");
    fallback = !strcmp(mode, "fallback");
    assert(!takeover() && native && !source_port && access(PARKED, F_OK));
    assert(!access(CP_DISPLAY, F_OK) && !kill(sender, 0));
    if (fallback) {
        assert(sender == previous && strcmp(destination.dst, live.dst));
    } else {
        assert(sender != previous && !strcmp(destination.dst, live.dst));
        assert(atoi(port_text) == live.port && !input_since && !last_au);
    }
    assert(!release());
}

int main(int argc, char **argv)
{
    assert(argc == 2 && !mkdir(CP_RUN, 0700));
    const char *mode = argv[1];
    const char selection[] = "cluster=carplay\nnavigation_tile=native_navigation\n";
    assert(!publish(SELECTION, selection, sizeof(selection)-1));
    sender = receiver = getpid();
    destination = live;
    if (!strcmp(mode, "probe")) interrupt = PROBE;
    if (!strcmp(mode, "park")) interrupt = PARK;
    if (!strcmp(mode, "before-bind")) interrupt = BEFORE_BIND;
    if (!strcmp(mode, "bind")) interrupt = BIND;
    if (!strcmp(mode, "no-ack")) interrupt = NO_ACK;
    assert(!step(0, 1) && native);
    if (interrupt == NO_ACK) {
        assert(step(400, 1) < 0 && !restores && !access(PARKED, F_OK));
        return 0;
    }
    assert(!step(400, 1));
    if (interrupt) {
        assert(native && !source_port && !state.bound && access(PARKED, F_OK));
        assert(restores == (interrupt != PROBE) && sender == getpid() && !access(CP_DISPLAY, F_OK));
        assert((!access(CONTROL, F_OK)) == (interrupt == BIND));
        interrupt = NONE;
        state.connected = 1;
        assert(!step(1500, 1) && native);
        assert(!step(499, 1) && native);
        assert(!step(1, 1));
        first_output();
        return 0;
    }
    first_output();
    if (!strcmp(mode, "scene")) {
        const char scene[] = "center=1\npreset=1\ninsets=56,80,368,368\nscene=full,top,u,u,u\n";
        assert(!publish(SETTINGS, scene, sizeof(scene)-1));
        assert(!step(0, 0));
    }

    int stall = !strcmp(mode, "stall");
    if (stall) {
        for (int i = 0; i < 6; ++i) assert(!step(500, 1));
    } else {
        state.connected = !strcmp(mode, "wireless");
        fail_restore = !strcmp(mode, "restore");
        stale_ack = !strcmp(mode, "stale");
        held = !strcmp(mode, "held");
        assert(!step(4499, 0) && state.bound == PORT && !restores);
        if (!strcmp(mode, "quick")) {
            state.connected = 1;
            ++state.out;
            assert(!step(1, 1) && active && !restores && state.bound == PORT);
            return 0;
        }
        if (stale_ack || held) {
            if (stale_ack) state.bound = 0; /* old bound=0 is not an acknowledgement */
            assert(step(1, 0) < 0 && !restores && !access(PARKED, F_OK));
            return 0;
        }
        assert(!step(1, 0));
    }
    assert(restores == 1 && !state.bound && !active && sender == getpid());
    assert(!access(CP_DISPLAY, F_OK));
    if (!strcmp(mode, "scene")) {
        struct cp_display display;
        int fd = open(CP_DISPLAY, O_RDONLY);
        assert(fd >= 0 && read(fd, &display, sizeof(display)) == sizeof(display));
        close(fd);
        assert(!strncmp(display.url, "maps:/car/instrumentcluster?", strlen("maps:/car/instrumentcluster?")));
    }
    if (fail_restore) {
        assert(!native && !access(PARKED, F_OK));
        fail_restore = 0;
        assert(!restore());
    }
    assert(native && access(PARKED, F_OK));
    if (!strcmp(mode, "port") || !strcmp(mode, "interface") ||
        !strcmp(mode, "address") || !strcmp(mode, "fallback")) {
        change_destination(mode);
        return 0;
    }

    /* A reconnected socket with unchanged counters is not a new stream. */
    state.connected = 1;
    int delay = stall ? 10000 : 2000;
    if (!strcmp(mode, "wireless")) {
        assert(!step(delay, 0) && native);
        assert(!step(400, 1) && native);
        assert(!step(399, 1) && native);
    } else {
        assert(!step(delay - 500, 1) && native);
        assert(!step(499, 1) && native);
    }
    assert(!step(1, 1));
    first_output();
    return 0;
}
