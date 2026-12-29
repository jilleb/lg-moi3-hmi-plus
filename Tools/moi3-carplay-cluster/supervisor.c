/*
 * Coordinate CarPlay activation, cluster transport and steering wheel input.
 *
 * Start the sender in monitor mode. Require fresh H.264 access units before
 * detaching native navigation. The sender acknowledges the requested UDP
 * source port with bound=<port>; ready=1 separately confirms that it finished
 * writing a complete IDR on that binding.
 *
 * On silence, unbind RTP but keep the receiver, sender and secondary display
 * available for the next phone session. Reap an unresponsive sender before
 * restoring native. Keep the journal until the route and MS-S socket agree.
 */
#define _GNU_SOURCE
#include "settings.h"
#include "handover.h"
#include <pwd.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>

#define STATE CP_RUN "/sender.state"
#define CONTROL CP_RUN "/sender.ctl"
#define READY CP_RUN "/ready"
#define PARKED CP_RUN ".parked"  /* survives systemd RuntimeDirectory cleanup */
#define SENDER "./carplay-sender"
#define TILE "./carplay-tile"
#define GUARD "/tmp/moi3-aa-cluster/guard.status"
#define TAKEOVER_MS 9000

int wheel_main(void);
static volatile sig_atomic_t stopping;
static pid_t sender, wheel, receiver, tile;
static int cluster_monitor;
static long tile_retry_at, cluster_retry_at;
static struct endpoint destination;
static char port_text[12];
static int source_port, active;
static long input_since, input_progress, progress, retry_at;
static unsigned long last_au, last_out;

static void stop(int sig) { (void)sig; stopping = 1; }
static long now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static pid_t spawn(char *const argv[], int output)
{
    pid_t parent = getpid(), pid = fork();
    if (pid) return pid;
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent) _exit(1);
    if (!argv) _exit(wheel_main());
    if (output >= 0 && dup2(output, STDOUT_FILENO) < 0) _exit(1);
    execvp(argv[0], argv);
    _exit(127);
}

static void terminate(pid_t *pid)
{
    if (*pid > 0) {
        kill(*pid, SIGTERM);
        for (int i = 0; i < 20; ++i) {
            if (waitpid(*pid, NULL, WNOHANG) == *pid) { *pid = 0; return; }
            usleep(25000);
        }
        kill(*pid, SIGKILL);
        while (waitpid(*pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    *pid = 0;
}

/* Only fixed, bounded child outputs: the factory PID or one timing sample. */
static int run(char *const argv[], char *reply, size_t size, int timeout_ms)
{
    int p[2], status;
    if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = spawn(argv, p[1]);
    close(p[1]);
    long until = now() + timeout_ms;
    int ok = 0;
    while (pid > 0 && now() < until) {
        if (waitpid(pid, &status, WNOHANG) == pid) {
            ok = WIFEXITED(status) && !WEXITSTATUS(status);
            pid = 0;
            break;
        }
        usleep(25000);
    }
    terminate(&pid);
    if (ok && reply) {
        ssize_t n = read(p[0], reply, size - 1);
        if (n <= 0) ok = 0;
        else reply[n] = 0;
    }
    close(p[0]);
    return ok ? 0 : -1;
}

static int restore(void)
{
    char text[96];
    int rc = read_text(PARKED, text, sizeof(text));
    if (rc) return rc == 1 ? 0 : -1;
    struct native_owner parked = {0};
    int end = 0;
    /* A port-only journal from an earlier worker can only recover that port. */
    if (sscanf(text, "%5d%n", &parked.port, &end) != 1 || parked.port < 1 || parked.port > 65535) return -1;
    if (strcmp(text + end, "\n")) {
        int used = 0;
        if (text[end] != ' ' || sscanf(text + end, " %9ld %20llu %37[0-9A-Fa-f:]%n",
            &parked.pid, &parked.started, parked.peer, &used) != 3 || strcmp(text + end + used, "\n") ||
            parked.pid <= 0 || !parked.started) return -1;
    }
    if (!cluster_port_free(parked.port) && cluster_port() != parked.port) return -1;
    if (cluster_restore(&parked)) return -1;
    return unlink(PARKED);
}

static int release(void)
{
    terminate(&wheel);
    /* Reap the actual socket owner before touching native rendering. */
    terminate(&sender);
    if (receiver) unlink(MIB3_HELP_SOCK_DEFAULT);
    unlink(STATE);
    unlink(CONTROL);
    source_port = active = 0;
    last_au = last_out = input_since = input_progress = retry_at = 0;
    return restore();
}

static int monitor(int cluster)
{
    unlink(MIB3_HELP_SOCK_DEFAULT);
    if (cluster) {
        snprintf(port_text, sizeof(port_text), "%d", destination.port);
        sender = spawn((char *[]){ SENDER, "--monitor", "--dst", destination.dst, "--port", port_text,
                       "--in", "unix:" MIB3_HELP_SOCK_DEFAULT, "--conn-state", STATE, "--ctl", CONTROL, NULL }, -1);
    } else {
        sender = spawn((char *[]){ SENDER, "--monitor", "--in", "unix:" MIB3_HELP_SOCK_DEFAULT,
                       "--conn-state", STATE, "--ctl", "", NULL }, -1);
    }
    if (sender <= 0) return -1;
    struct stat st;
    for (int i = 0; i < 40 && lstat(MIB3_HELP_SOCK_DEFAULT, &st); ++i) usleep(25000);
    struct passwd *account = getpwnam("sint_sec_carplay_display");
    if (!account || lstat(MIB3_HELP_SOCK_DEFAULT, &st) || !S_ISSOCK(st.st_mode) ||
        chmod(MIB3_HELP_SOCK_DEFAULT, 0600) || lchown(MIB3_HELP_SOCK_DEFAULT, account->pw_uid, -1)) return -1;
    if (!access("/smack/load2", F_OK) && run((char *[]){"chsmack", "-a", "carplay::app",
        MIB3_HELP_SOCK_DEFAULT, NULL}, NULL, 0, 2000)) return -1;
    cluster_monitor = cluster;
    return 0;
}

static int enable(int cluster)
{
    char reply[64];
    if (!receiver || kill(receiver, 0)) {
        if (run((char *[]){"python", "-B", "./activate.py", NULL}, reply, sizeof(reply), 15000)) return -1;
        int pid;
        if (sscanf(reply, "%d", &pid) != 1 || pid <= 1) return -1;
        receiver = pid;
    }
    return monitor(cluster);
}

static int change_area(int area)
{
    struct sockaddr_un address = { .sun_family = AF_UNIX, .sun_path = ZOOM_SOCKET };
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;
    char command[] = { 'v', '0' + area, '\n' };
    int ok = !connect(fd, (struct sockaddr *)&address, sizeof(address)) &&
             send(fd, command, sizeof(command), MSG_NOSIGNAL) == sizeof(command);
    close(fd);
    return ok ? 0 : -1;
}

struct stream { int connected, ready, bound; unsigned long au, out; long stamp; };
static int sender_state(struct stream *s)
{
    char text[256];
    return !read_text(STATE, text, sizeof(text)) &&
           sscanf(text, "conn=%d ready=%d bound=%d au=%lu out=%lu ms=%ld", &s->connected, &s->ready,
                  &s->bound, &s->au, &s->out, &s->stamp) == 6;
}

static int stream_state(struct stream *s)
{
    return sender_state(s) && s->connected;
}

static int aa_busy(void)
{
    char status[768];
    if (read_text(GUARD, status, sizeof(status))) return 0;
    char *stamp = strstr(status, "uptime=");
    return stamp && now()/1000 - atol(stamp + 7) < 6 && strstr(status, "cluster_routed=1");
}

/* The probe can finish before the next 200 ms sender publication. Accept
 * the same AU only within the existing freshness window, never indefinitely. */
static int fresh_input(const struct stream *s, long t)
{
    return s->au && s->au >= last_au && !s->bound && s->stamp <= t && t - s->stamp <= 600 &&
           (s->au > last_au || t - input_progress <= 600);
}

static int journal(const struct native_owner *owner)
{
    struct selection wanted;
    struct stream s;
    if (stopping || selection(&wanted) || wanted.cluster != CARPLAY || aa_busy() ||
        !stream_state(&s) || !fresh_input(&s, now())) return -1;
    /* A timed-out RSI POST may still apply. Publish ownership before detaching. */
    char text[96];
    int n = snprintf(text, sizeof(text), "%d %ld %llu %s\n", owner->port, owner->pid, owner->started, owner->peer);
    last_au = s.au;
    last_out = s.out;
    return publish(PARKED, text, n);
}

enum stream_result { STREAM_OK, INPUT_QUIET, OUTPUT_STALLED };

/* Before the first bind request the monitor cannot own the port. A failed
 * park may still have detached native, so resolve its journal either way. */
static int resume_monitor(enum stream_result reason)
{
    source_port = active = 0;
    input_since = input_progress = 0;
    if (restore()) sleep(2);  /* main retries before any new takeover */
    retry_at = now() + (reason == INPUT_QUIET ? 2000 : 10000);
    return 0;
}

/* A bind may be in flight even if source_port has not been acknowledged.
 * Keep unbind in place so the sender accepts the same bind command again. */
static int handback(int port, enum stream_result reason)
{
    terminate(&wheel);
    if (publish(CONTROL, "unbind", 6)) return -1;
    long requested = now();
    while (!stopping && now() - requested < 2500) {
        struct stream s;
        if (sender_state(&s) && !s.bound && s.stamp > requested && s.stamp <= now() &&
            cluster_port_free(port)) {
            last_au = s.au;
            last_out = s.out;
            return resume_monitor(reason);
        }
        usleep(50000);
    }
    return -1;  /* no proof of unbind: release() must reap the socket owner */
}

/* A free port is only permission to try. The sender reports bound=<port>
 * after bind/connect; ready and the first complete IDR remain a separate gate. */
static int bind_port(int port, const char *cmd, int len, long started)
{
    long deadline = now() + 2000;
    if (deadline > started + TAKEOVER_MS) deadline = started + TAKEOVER_MS;
    long requested = 0, retry_after = 0;
    while (!stopping && now() < deadline) {
        struct selection wanted;
        struct stream s;
        if (selection(&wanted) || wanted.cluster != CARPLAY || aa_busy() || !sender_state(&s)) break;
        if (!s.connected) {
            if (requested || retry_after) return handback(port, INPUT_QUIET);
            return resume_monitor(INPUT_QUIET);
        }
        long t = now();
        if (t >= deadline) break;
        if (requested) {
            if (s.bound == port && s.stamp >= requested && s.stamp <= t) {
                source_port = port;
                input_progress = t;
                progress = started;
                return 0;
            }
            if (s.bound || t - requested >= 800) {
                /* ctl_poll deduplicates identical commands. Leave unbind in
                 * place through a sender publication before reusing the seed. */
                if (publish(CONTROL, "unbind", 6)) return -1;
                requested = 0;
                retry_after = t + 200;
            }
        } else if (!s.bound && s.stamp >= retry_after && cluster_port_free(port)) {
            if (publish(CONTROL, cmd, len)) return -1;
            requested = t;
        }
        usleep(50000);
    }
    if (requested) (void)publish(CONTROL, "unbind", 6);
    return -1;
}

static int takeover(void)
{
    int port = cluster_port();
    if (port <= 0 || aa_busy()) return 0;
    /* A monitor survives multiple native sessions. Its destination is fixed
     * at exec; replace it while native still owns the port, never mid-park. */
    struct endpoint next;
    int fallback = cluster_endpoint(&next);
    if (fallback < 0) return 0;
    if (next.port != destination.port || strcmp(next.dst, destination.dst)) {
        if (fallback) return 0;
        if (release()) return -1;
        destination = next;
        return monitor(1);  /* require fresh input from the replacement */
    }
    long started = now();
    char reply[96], cmd[128];
    int len = snprintf(cmd, sizeof(cmd), "bind %d", port);
    unsigned seq;
    unsigned long clock, stamp;
    if (!run((char *[]){ SENDER, "--probe", "--probe-video-only", "--dst", destination.dst,
              "--port", port_text, "--probe-secs", "1", "--probe-count", "8", "--seed", NULL },
              reply, sizeof(reply), 2200) && sscanf(reply, "%u %lu %lu", &seq, &clock, &stamp) == 3 &&
              seq <= 65535 && clock <= 0x1ffffffffUL && stamp <= (unsigned long)now())
        len += snprintf(cmd + len, sizeof(cmd) - len, " %u %lu %lu", seq, clock, stamp);
    if (cluster_park(port, journal)) {
        struct stream s;
        return resume_monitor(stream_state(&s) && fresh_input(&s, now()) ? OUTPUT_STALLED : INPUT_QUIET);
    }
    return bind_port(port, cmd, len, started);
}

/* A stalled encoder is different from a quiet phone. Charge output stalls
 * only while input advances; don't bill the first resumed frame for the gap. */
static enum stream_result watch_stream(const struct stream *s, long t)
{
    int advancing = s && s->au > last_au;
    if (advancing) {
        if (active && t - input_progress >= 1000) progress = t;
        last_au = s->au;
        input_progress = t;
    }
    if (s && s->ready && s->bound == source_port && s->out > last_out) {
        last_out = s->out;
        active = 1;
        progress = t;
    }
    if (t - input_progress >= 4500) return INPUT_QUIET;
    if (!active) return s && t - progress >= TAKEOVER_MS ? OUTPUT_STALLED : STREAM_OK;
    return advancing && t - progress >= 3000 ? OUTPUT_STALLED : STREAM_OK;
}

static int supervise(int cluster, int route)
{
    static struct cp_display advertised;
    static int pending_area = -1;
    struct cp_display next;
    if (!cluster || display_settings(&next)) {
        if (route) {
            unlink(CP_DISPLAY);
            return -1;
        }
        next = (struct cp_display){.area = CP_CENTER_SPLIT, .url = "maps:/car/instrumentcluster/map"};
    }
    if (sender > 0 && waitpid(sender, NULL, WNOHANG) == sender) {
        sender = 0;
        return -1;
    }
    if (sender > 0 && kill(receiver, 0)) return -1;
    if (!sender) {
        if (enable(route)) return -1;
        pending_area = -1;
    } else if (advertised.area != next.area) {
        /* Custom geometry and scene are negotiated only on reconnect. */
        pending_area = next.area == CP_CUSTOM ? -1 : next.area;
    }
    if (access(CP_DISPLAY, F_OK) || memcmp(&advertised, &next, sizeof(next))) {
        if (publish(CP_DISPLAY, &next, sizeof(next))) return -1;
        advertised = next;
    }
    if (pending_area >= 0 && !change_area(pending_area)) pending_area = -1;
    if (!route) return 0;
    struct stream s;
    long t = now();
    int connected = stream_state(&s);
    if (!source_port) {
        if (!connected) {
            input_since = 0;
            return 0;
        }
        if (!s.au || s.au == last_au) {
            if (t - input_progress > 600) input_since = 0;
            return 0;
        }
        input_progress = t;
        last_au = s.au;
        if (!input_since) input_since = t;
        if (t - input_since < 400 || t < retry_at) return 0;
        retry_at = t + 2000;
        return takeover();
    }
    enum stream_result result = watch_stream(connected ? &s : NULL, t);
    if (result != STREAM_OK) return handback(source_port, result);
    if (active && (wheel <= 0 || waitpid(wheel, NULL, WNOHANG) != 0)) wheel = spawn(NULL, -1);
    return 0;
}

static void tile_stop(void)
{
    terminate(&tile);
    unlink(CP_TILE_SOCKET);
    unlink(CP_TILE_LIVE);
}

static void tile_update(int selected)
{
    if (!selected) {
        if (tile) tile_stop();
        tile_retry_at = 0;
        return;
    }
    if (tile > 0) {
        if (waitpid(tile, NULL, WNOHANG) == 0) return;
        tile = 0;
        tile_stop();
    }
    long t = now();
    if (t < tile_retry_at) return;
    tile_retry_at = t + 2000;
    tile = spawn((char *[]){TILE, NULL}, -1);
}

int main(int argc, char **argv)
{
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    unlink(READY);
    unlink(CP_DISPLAY);
    unlink(CP_TILE_READY);
    tile_stop();
    if (argc == 2 && !strcmp(argv[1], "--restore")) return release() != 0;
    if (argc != 1 || release() || publish(READY, "1\n", 2)) return 1;
    int tile_supported = !access(TILE, X_OK) && !publish(CP_TILE_READY, "1\n", 2);
    int selected = 0;
    while (!stopping) {
        struct selection wanted;
        struct stat st;
        char preference[8];
        int settings_ok = !lstat(CP_SETTINGS, &st) && S_ISDIR(st.st_mode);
        int tile_selected = tile_supported && settings_ok &&
                            !read_text(CP_SETTINGS "/carplay-home-tile", preference, sizeof(preference)) &&
                            !strcmp(preference, "1\n");
        int sources_ok = settings_ok && !selection(&wanted);
        int cluster = sources_ok && wanted.cluster == CARPLAY;
        /* Display negotiation follows the selected outputs, not RTP ownership
         * or a transient sender restart. Home alone still needs stream 111. */
        if (selected && !cluster && !tile_selected) unlink(CP_DISPLAY);
        selected = cluster || tile_selected;
        tile_update(tile_selected);
        int route = cluster && sender && cluster_monitor;
        if (cluster && !route && now() >= cluster_retry_at) {
            route = cluster_endpoint(&destination) >= 0;
            if (!route) cluster_retry_at = now() + 5000;
        }
        if (!cluster) cluster_retry_at = 0;
        if (sender && ((!route && !tile_selected) || cluster_monitor != route)) {
            /* Reap the RTP socket owner before handback, then reread preferences. */
            if (release()) sleep(2);
            continue;
        }
        if (!source_port) {
            if (restore()) { sleep(2); continue; }
        }
        int projected = !sources_ok || !project(wanted);
        if ((route && !projected) || ((route || tile_selected) && supervise(cluster, route))) {
            release();
            if (route) cluster_retry_at = now() + 10000;
            else sleep(2);
            continue;
        }
        usleep(cluster || tile_selected ? 200000 : 500000);
    }
    unlink(CP_TILE_READY);
    tile_stop();
    unlink(READY);
    unlink(CP_DISPLAY);
    return release() != 0;
}
