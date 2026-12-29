/* Exercise the actual service read boundary, status freshness and transitions. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifndef ROOT
#define ROOT ""
#endif
#define DISABLED ROOT "/vw/moi3-hmi-trial/cluster-overlays.disabled"
#define READY ROOT "/run/hmiplus-cluster-overlays/ready"
#define AA_GUARD ROOT "/tmp/moi3-aa-cluster/guard.status"
#define CP_STATE ROOT "/run/hmiplus-carplay/sender.state"

static int client, server;

static void ensure_dir(const char *path)
{
    if (mkdir(path, 0755) != 0) assert(errno == EEXIST);
}

static void remove_file(const char *path)
{
    if (unlink(path) != 0) assert(errno == ENOENT);
}

static void write_text(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    assert(fd >= 0);
    size_t length = strlen(text);
    assert(write(fd, text, length) == (ssize_t)length);
    assert(close(fd) == 0);
}

static unsigned long long mono_sec(void)
{
    struct timespec ts;
    assert(clock_gettime(CLOCK_BOOTTIME, &ts) == 0);
    return (unsigned long long)ts.tv_sec;
}

static unsigned long long mono_ms(void)
{
    struct timespec ts;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (unsigned long long)ts.tv_sec * 1000ULL +
           (unsigned long long)(ts.tv_nsec / 1000000L);
}

static unsigned long long stale_sec(void)
{
    unsigned long long now = mono_sec();
    return now >= 7 ? now - 7 : now + 100;
}

static unsigned long long stale_ms(void)
{
    unsigned long long now = mono_ms();
    return now >= 700 ? now - 700 : now + 5000;
}

static void write_aa(unsigned long long uptime, const char *state,
                     int router, int tile)
{
    char text[768];
    int n = snprintf(text, sizeof(text),
                     "state=%s helper_pid=1234 frames=42 restarts=0 uptime=%llu "
                     "last_progress=%llu tile_routed=%d cluster_routed=%d "
                     "route_contract=attached route_owned=1 encoder_rate=off "
                     "encoder_fps=unknown rate_owned=0 quality_resolution=720 "
                     "quality_fps=30\n",
                     state, uptime, uptime, tile, router);
    assert(n > 0 && n < (int)sizeof(text));
    write_text(AA_GUARD, text);
}

static void write_aa_carplay_style(unsigned long long uptime)
{
    char text[256];
    int n = snprintf(text, sizeof(text),
                     "state=live helper_pid=1234 frames=42 restarts=0 uptime=%llu "
                     "last_progress=%llu tile_routed=0 cluster_routed=1\n",
                     uptime, uptime);
    assert(n > 0 && n < (int)sizeof(text));
    write_text(AA_GUARD, text);
}

static void write_cp(unsigned long long ms, int conn, int ready,
                     unsigned long long bound, unsigned long long au,
                     unsigned long long out)
{
    char text[256];
    int n = snprintf(text, sizeof(text),
                     "conn=%d ready=%d bound=%llu au=%llu out=%llu ms=%llu seq=7\n",
                     conn, ready, bound, au, out, ms);
    assert(n > 0 && n < (int)sizeof(text));
    write_text(CP_STATE, text);
}

static void connect_pair(const char *path)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    assert(strlen(path) < sizeof(addr.sun_path));
    strcpy(addr.sun_path, path);
    int listener = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(listener >= 0);
    assert(bind(listener, (void *)&addr, sizeof(addr)) == 0);
    assert(listen(listener, 1) == 0);
    client = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(client >= 0);
    assert(connect(client, (void *)&addr, sizeof(addr)) == 0);
    server = accept(listener, NULL, NULL);
    assert(server >= 0);
    assert(close(listener) == 0);
    assert(unlink(path) == 0);
}

enum { CLEAR = 2 };

static void check(uint32_t event, uint32_t tech, uint32_t state,
                  size_t bytes, int expected)
{
    uint32_t packet[250] = {event, tech, event == 102 ? state : 1, state, 300};
    uint32_t received[250];
    memset(received, 0xa5, sizeof(received));
    assert(write(client, packet, bytes) == (ssize_t)bytes);
    errno = EBUSY;
    assert(read(server, received, sizeof(received)) == (ssize_t)bytes);
    assert(errno == EBUSY);
    if (expected == CLEAR) {
        assert(received[0] == (tech == 0 ? 102u : 100u));
        assert(received[1] == tech);
        for (size_t i = 8; i < bytes; ++i) assert(((unsigned char *)received)[i] == 0);
    } else if (expected) {
        assert(received[0] == UINT32_MAX);
        assert(!memcmp(packet + 1, received + 1, bytes - 4));
    } else {
        assert(!memcmp(packet, received, bytes));
    }
}

int main(int argc, char **argv)
{
    int unavailable = argc == 2 && !strcmp(argv[1], "unavailable");
    int blocked = argc == 2 && !strcmp(argv[1], "blocked");

    ensure_dir(ROOT "/tmp");
    ensure_dir(ROOT "/tmp/moi3-aa-cluster");
    ensure_dir(ROOT "/run");
    ensure_dir(ROOT "/run/hmiplus-carplay");
    remove_file(DISABLED);

    if (unavailable || blocked) {
        assert(access(READY, F_OK) != 0);
        write_aa(mono_sec(), "live", 1, 0);
        write_cp(mono_ms(), 1, 1, 42800, 120, 118);
        connect_pair(ROOT "/tmp/Simple_Socket");
        check(100, 0, 1, 1000, 0);
        check(101, 1, 1, 1000, 0);
        puts("Cluster overlays: unarmed hook left factory traffic unchanged");
        return 0;
    }

    assert(access(READY, F_OK) == 0);
    connect_pair(ROOT "/tmp/Simple_Socket");
    remove_file(AA_GUARD);
    remove_file(CP_STATE);
    check(100, 0, 1, 1000, 0);
    check(101, 1, 1, 1000, 0);

    /* Android Auto: default suppression only while its cluster route is live. */
    write_aa(mono_sec(), "live", 1, 0);
    check(100, 0, 1, 1000, CLEAR);
    check(101, 0, 1, 1000, 1);
    write_text(AA_GUARD, "state=live uptime=bad cluster_routed=1 route_contract=attached route_owned=1\n");
    check(100, 0, 1, 1000, 0);
    write_aa(mono_sec(), "live", 1, 0);
    check(102, 0, 1, 1000, 0);
    check(102, 0, 0, 1000, 0);
    check(103, 0, 1, 1000, 0);
    check(100, 0, 1, 8, 0);
    check(101, 0, 1, 9, 1);
    check(100, 0, 1, 12, 1);
    check(100, 2, 1, 1000, 0);
    check(101, 1, 1, 1000, 0);

    write_aa(mono_sec(), "live_idle", 1, 0);
    check(100, 0, 1, 1000, 1);
    write_aa(mono_sec(), "native_cluster", 0, 1);
    check(100, 0, 1, 1000, 0);
    check(101, 0, 1, 1000, 0);
    write_aa(mono_sec(), "routing_failed", 0, 1);
    check(100, 0, 1, 1000, 0);
    write_aa(mono_sec(), "native_cluster", 1, 0);
    check(100, 0, 1, 1000, 0);
    write_aa(stale_sec(), "live", 1, 0);
    check(100, 0, 1, 1000, 0);
    write_aa(mono_sec() + 100, "live", 1, 0);
    check(100, 0, 1, 1000, 0);
    write_aa_carplay_style(mono_sec());
    check(100, 0, 1, 1000, 0);
    write_aa(mono_sec(), "live", 1, 0);
    check(100, 0, 1, 1000, CLEAR);

    /* CarPlay: sender.state connected, ready, bound and producing output. */
    remove_file(AA_GUARD);
    write_cp(mono_ms(), 1, 1, 42800, 120, 118);
    check(100, 1, 1, 1000, CLEAR);
    check(101, 1, 1, 1000, 1);
    check(102, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 65536, 120, 118);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 42800, 120, 118);
    check(102, 1, 0, 1000, 0);
    check(103, 1, 1, 1000, 0);
    check(100, 1, 0, 1000, 0);
    check(100, 1, 1, 12, 0);
    check(100, 1, 1, 16, 1);
    check(100, 1, 0, 16, 0);
    check(101, 1, 1, 8, 0);
    check(100, 0, 1, 1000, 0);

    write_cp(mono_ms(), 0, 0, 0, 0, 0);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 0, 42800, 0, 0);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 0, 120, 118);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 42800, 120, 0);
    check(100, 1, 1, 1000, 0);
    write_cp(stale_ms(), 1, 1, 42800, 120, 118);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms() + 5000, 1, 1, 42800, 120, 118);
    check(100, 1, 1, 1000, 0);
    remove_file(CP_STATE);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 42800, 120, 118);
    check(100, 1, 1, 1000, CLEAR);

    /* Each technology requires its own live producer. */
    write_aa(mono_sec(), "live", 1, 0);
    check(100, 0, 1, 1000, CLEAR);
    check(100, 1, 1, 1000, 1);
    write_cp(stale_ms(), 1, 1, 42800, 120, 118);
    check(100, 0, 1, 1000, 1);
    check(100, 1, 1, 1000, 0);
    write_cp(mono_ms(), 1, 1, 42800, 120, 118);
    write_aa(mono_sec(), "native_cluster", 0, 1);
    check(100, 0, 1, 1000, 0);
    check(100, 1, 1, 1000, CLEAR);
    write_aa(mono_sec(), "live", 1, 0);

    /* The disabled marker toggles suppression per update. */
    int fd = open(DISABLED, O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0);
    assert(close(fd) == 0);
    check(100, 0, 1, 1000, 0);
    check(101, 0, 1, 1000, 0);
    check(100, 1, 1, 1000, 0);
    check(101, 1, 1, 1000, 0);
    assert(unlink(DISABLED) == 0);
    /* One clear per phone, even when the first hidden update is a
     * maneuver. A short CP record must not consume the pending clear. */
    check(101, 1, 1, 9, 1);
    check(101, 0, 1, 1000, CLEAR);
    check(101, 1, 1, 1000, CLEAR);
    check(100, 0, 1, 1000, 1);
    check(101, 0, 1, 1000, 1);
    check(100, 1, 1, 1000, 1);
    check(101, 1, 1, 1000, 1);

    /* Genuine clears before the next update cancel our synthetic one. */
    write_text(DISABLED, "");
    check(100, 0, 1, 1000, 0);
    check(100, 1, 1, 1000, 0);
    check(102, 0, 0, 1000, 0);
    check(100, 1, 0, 1000, 0);
    remove_file(DISABLED);
    check(101, 0, 1, 1000, 1);
    check(101, 1, 1, 1000, 1);

    assert(close(client) == 0);
    char buf[1000];
    assert(read(server, buf, sizeof(buf)) == 0);
    assert(close(server) == 0);
    connect_pair(ROOT "/tmp/Simple_Socket.other");
    check(100, 0, 1, 1000, 0);
    check(101, 1, 1, 1000, 0);
    assert(close(client) == 0);
    assert(read(server, buf, sizeof(buf)) == 0);
    assert(close(server) == 0);

    uint32_t record[250] = {100, 0, 1, 1, 300};
    uint32_t received[250];
    fd = open(ROOT "/tmp/plain_record", O_RDWR | O_CREAT | O_TRUNC, 0644);
    assert(fd >= 0);
    assert(write(fd, record, sizeof(record)) == (ssize_t)sizeof(record));
    assert(lseek(fd, 0, SEEK_SET) == 0);
    errno = EBUSY;
    assert(read(fd, received, sizeof(received)) == (ssize_t)sizeof(received));
    assert(errno == EBUSY);
    assert(!memcmp(record, received, sizeof(record)));
    assert(close(fd) == 0);

    puts("Cluster overlays: AA, CarPlay, readiness, live toggle and unrelated traffic passed");
    return 0;
}
