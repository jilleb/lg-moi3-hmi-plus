/* Loaded only by simplenav.service. Suppress the phone turn and maneuver
 * records that feed the factory cluster overlays while HMI+ is projecting the
 * matching phone map onto the cluster. Neither phone app nor NavSD changes. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* glibc's unwrapped alias preserves read cancellation and error semantics. */
extern ssize_t __read(int, void *, size_t);

#ifndef ROOT
#define ROOT ""
#endif
#define SETTINGS ROOT "/vw/moi3-hmi-trial"
#define DISABLED SETTINGS "/cluster-overlays.disabled"
#define READY ROOT "/run/hmiplus-cluster-overlays/ready"
#define SIMPLE_SOCKET ROOT "/tmp/Simple_Socket"
#define AA_GUARD ROOT "/tmp/moi3-aa-cluster/guard.status"
#define CP_STATE ROOT "/run/hmiplus-carplay/sender.state"

enum {
    RECORD_SIZE = 1000,
    TURN = 100,
    MANEUVER = 101,
    ROUTE = 102,
    AA = 0,
    CARPLAY = 1,
    AA_FRESH_SECONDS = 6,
    CP_FRESH_MS = 600
};

static int available;
static atomic_uint forwarded[2];

/* systemd also runs root ExecStartPre helpers with the unit environment.
 * Only the unprivileged simplenav receiver owns this hook. */
static int process_allowed(void)
{
#ifdef CLUSTER_OVERLAYS_TEST
    return 1;
#else
    return geteuid() != 0 && program_invocation_short_name &&
           !strcmp(program_invocation_short_name, "simplenav");
#endif
}

/* systemd owns the lifetime of the runtime directory. If the service user
 * cannot see preferences or report readiness, keep factory behavior. */
__attribute__((constructor)) static void ready(void)
{
    if (!process_allowed() || access(SETTINGS, X_OK) != 0) return;
    int fd = open(READY, O_CREAT | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return;
    close(fd);
    available = 1;
}

static int read_status(const char *path, char *text, size_t size)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return 0;
    struct stat st;
    /* Both producers rename complete, single-line snapshots. A partial
     * read or a malformed snapshot must not suppress factory guidance. */
    ssize_t n = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
        (size_t)st.st_size < size)
        n = __read(fd, text, size);
    close(fd);
    if (n <= 0 || n != st.st_size || text[n - 1] != '\n') return 0;
    text[n - 1] = '\0';
    return strcspn(text, "\r\n") == (size_t)n - 1;
}

/* Match whole space-delimited fields, never suffixes such as unbound=. */
static int field_u64(const char *text, const char *key, unsigned long long *out)
{
    const char *v = strstr(text, key);
    if (!v) return 0;
    v += strlen(key);
    if (!*v || *v == ' ') return 0;
    unsigned long long value = 0;
    for (; *v && *v != ' '; ++v) {
        if (*v < '0' || *v > '9') return 0;
        unsigned digit = *v - '0';
        if (value > (ULLONG_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    *out = value;
    return 1;
}

/* guard.status uses /proc/uptime, which includes suspended time. The
 * shipped AA guard enables the route contract; the CarPlay guard does not. */
static int aa_active(void)
{
    char text[512];
    struct timespec ts;
    unsigned long long uptime;
    if (!read_status(AA_GUARD, text, sizeof(text)) ||
        (strncmp(text, "state=live ", 11) && strncmp(text, "state=live_idle ", 16)) ||
        !strstr(text, " cluster_routed=1 ") || !strstr(text, " route_contract=attached ") ||
        !field_u64(text, " uptime=", &uptime) || clock_gettime(CLOCK_BOOTTIME, &ts)) return 0;
    unsigned long long now = ts.tv_sec;
    return uptime <= now && now - uptime < AA_FRESH_SECONDS;
}

/* The CarPlay sender publishes monotonic milliseconds every 200 ms. Active
 * projection requires a connected, ready, bound sender that has output. */
static int cp_active(void)
{
    char text[256];
    struct timespec ts;
    unsigned long long bound, out, stamp;
    if (!read_status(CP_STATE, text, sizeof(text)) ||
        strncmp(text, "conn=1 ready=1 ", 15) ||
        !field_u64(text, " bound=", &bound) || !bound || bound > 65535 ||
        !field_u64(text, " out=", &out) || !out ||
        !field_u64(text, " ms=", &stamp) || clock_gettime(CLOCK_MONOTONIC, &ts)) return 0;
    unsigned long long now = ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000;
    return stamp <= now && now - stamp <= CP_FRESH_MS;
}

static int from_phone(int fd)
{
    struct sockaddr_un address;
    socklen_t length = sizeof(address);
    return getsockname(fd, (struct sockaddr *)&address, &length) == 0 &&
           address.sun_family == AF_UNIX &&
           length >= offsetof(struct sockaddr_un, sun_path) + sizeof(SIMPLE_SOCKET) &&
           !memcmp(address.sun_path, SIMPLE_SOCKET, sizeof(SIMPLE_SOCKET));
}

static void filter(int fd, unsigned char *data, size_t length)
{
    uint32_t event, technology;
    if (length < 9) return;
    memcpy(&event, data, 4);
    memcpy(&technology, data + 4, 4);
    if ((event != TURN && event != MANEUVER && event != ROUTE) ||
        (technology != AA && technology != CARPLAY) || !from_phone(fd)) return;

    /* A real route end supersedes any pending clear. Never rewrite the
     * phone's route checks, including AA guidance activation. */
    if (event == ROUTE) {
        if (!data[8]) atomic_store(&forwarded[technology], 0);
        return;
    }
    if (technology == CARPLAY && event == TURN) {
        uint32_t state;
        if (length < 16) return;
        memcpy(&state, data + 12, 4);
        if (state == 0) {
            atomic_store(&forwarded[CARPLAY], 0);
            return;
        }
    }
    if (access(DISABLED, F_OK) == 0 || errno != ENOENT ||
        !(technology == AA ? aa_active() : cp_active())) {
        atomic_store(&forwarded[technology], 1);
        return;
    }

    /* Retire previously visible guidance once, in the receiver's own
     * dispatch loop. AA uses 102/inactive. For CarPlay use 100/state zero:
     * 102/inactive would signal termination of the entire phone session.
     * A short maneuver cannot carry the CarPlay state; wait for the next. */
    if ((technology == AA || length >= 16) && atomic_exchange(&forwarded[technology], 0)) {
        uint32_t clear = technology == AA ? ROUTE : TURN;
        memcpy(data, &clear, sizeof(clear));
        memset(data + 8, 0, length - 8);
        return;
    }

    /* Receive_Parsing ignores unknown events. Preserve the technology word
     * for the socket watchdog, and never return a fake EOF or short read. */
    memset(data, 0xff, sizeof(event));
}

/* Internal status reads use __read too so the hook cannot recurse. */
ssize_t read(int fd, void *buffer, size_t count)
{
    ssize_t size = __read(fd, buffer, count);
    if (available && count == RECORD_SIZE && size > 0) {
        int saved = errno;
        filter(fd, buffer, (size_t)size);
        errno = saved;
    }
    return size;
}
