/*
 * Native cluster video handover via RSI DisplayManagement.
 *
 * The cluster accepts video from the UDP source port used by multi-screen-server
 * (MS-S). Match socket inodes in /proc/<pid>/fd against /proc/net/udp{,6}
 * to identify that port independently of the multicast destination.
 *
 * Journal the port before clearing streamParameters on the native rendering
 * surface. Read the route back even after a failed POST: a timeout does not
 * establish whether the server applied the change. Only delete a surface if
 * a second read confirms the same route still needs replacement.
 *
 * Reattach the native stream or recreate the missing surface. RSI reports
 * configuration, not encoder activity. Verify stable MS-S socket ownership
 * across route readback; neither proves that frames are flowing.
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "handover.h"
#include "rsi.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NAV_SURFACE_NAME "navi-kombi-renderingsurface"
#define NAV_DISPLAY_NAME "navi-kombi-display"
#define NAV_STREAM_NAME  "navi-kombi-streamparameters"
#define MSS_NAME         "multi-screen-server"

#define DEFAULT_RSI_HOST "127.0.0.1"
#define DEFAULT_RSI_PORT 49600
#define DEFAULT_GROUP_DST "ff14::2:4"
#define DEFAULT_GROUP_PORT 42800
#define DEFAULT_IFACE "eth0.3"
#define DEFAULT_IFACE_ALT "eth0.5"
#define DEFAULT_MSS_BIN "/lge/app_ro/graphics/multi-display/multi-screen-server"

#define PATH_CAP 4096
#define URI_CAP 512
#define RESPONSE_CAP (1024u * 1024u)

/* ------------------------------------------------------------------------- */
/* small utilities                                                           */
/* ------------------------------------------------------------------------- */

static const char *env_nonempty(const char *key)
{
    const char *v = getenv(key);
    return (v && v[0]) ? v : NULL;
}

static const char *proc_root(void)
{
    const char *v = env_nonempty("MOI3_HANDOVER_PROC");
    return v ? v : "/proc";
}

static const char *sys_root(void)
{
    const char *v = env_nonempty("MOI3_HANDOVER_SYS");
    return v ? v : "/sys";
}

static int join_path(char *out, size_t cap, const char *root, const char *suffix)
{
    size_t rlen = strlen(root);
    while (rlen > 1 && root[rlen - 1] == '/')
        rlen--;
    int n;
    if (suffix[0] == '/')
        n = snprintf(out, cap, "%.*s%s", (int)rlen, root, suffix);
    else
        n = snprintf(out, cap, "%.*s/%s", (int)rlen, root, suffix);
    if (n < 0 || (size_t)n >= cap)
        return -1;
    return 0;
}

static int valid_uri(const char *u, const char *collection)
{
    char prefix[128];
    int n = snprintf(prefix, sizeof(prefix), "/displaymanagement/%s/", collection);
    if (n < 0 || (size_t)n >= sizeof(prefix))
        return 0;
    if (!u || strncmp(u, prefix, (size_t)n) != 0)
        return 0;
    const char *id = u + n;
    size_t len = strlen(id);
    if (len == 0 || len > 256)
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)id[i];
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static int copy_str(char *dst, size_t cap, const char *src)
{
    if (!src)
        return -1;
    size_t n = strlen(src);
    if (n == 0 || n >= cap)
        return -1;
    memcpy(dst, src, n + 1);
    return 0;
}

static int identifier_is(json_object *v, int want)
{
    if (json_object_is_type(v, json_type_int))
        return json_object_get_int64(v) == want;
    const char *s = rsi_string(v);
    if (!s || !*s) return 0;
    char *end;
    long n = strtol(s, &end, 10);
    return !*end && n == want;
}

static int optional_identifier(json_object *obj, const char *key, int want)
{
    json_object *v;
    return !json_object_object_get_ex(obj, key, &v) || identifier_is(v, want);
}

/* Find a named resource in a collection response.  Responses seen on the unit
 * are either a top-level array, {"status":...,"<collection>":[...]}, or
 * {"status":...,"data":[...]} (and the data wrapper may be an object). */
static json_object *response_list(json_object *root, const char *collection)
{
    if (json_object_is_type(root, json_type_array)) return root;
    json_object *v = member(root, collection);
    if (json_object_is_type(v, json_type_array)) return v;
    v = member(root, "data");
    if (json_object_is_type(v, json_type_array)) return v;
    v = member(v, collection);
    return json_object_is_type(v, json_type_array) ? v : NULL;
}

static int element_name_equals(json_object *el, const char *name)
{
    const char *n = string_field(el, "name");
    return n && strcmp(n, name) == 0;
}

static json_object *unique_named(json_object *list, const char *name, int allow_id_fallback)
{
    if (!list) return NULL;
    json_object *found = NULL, *fallback = NULL;
    int candidates = 0;
    size_t count = json_object_array_length(list);
    for (size_t i = 0; i < count; ++i) {
        json_object *el = json_object_array_get_idx(list, i);
        const char *n = string_field(el, "name");
        if (n && *n) {
            if (strcmp(n, name)) continue;
            if (found) return NULL;
            found = el;
        } else if (allow_id_fallback) {
            const char *id = string_field(el, "id");
            if (id && !strcmp(id, name)) {
                fallback = el;
                ++candidates;
            }
        }
    }
    return found ? found : candidates == 1 ? fallback : NULL;
}

/* Count exact-name objects in a single-resource response wrapper. */
static void response_count_named(json_object *v, const char *name,
                                 int depth, json_object **first, int *count)
{
    if (!v || depth > 6 || *count > 1)
        return;
    if (json_object_is_type(v, json_type_array)) {
        size_t len = json_object_array_length(v);
        for (size_t i = 0; i < len; i++) {
            json_object *el = json_object_array_get_idx(v, i);
            if (element_name_equals(el, name)) {
                if (*count == 0)
                    *first = el;
                (*count)++;
                if (*count > 1)
                    return;
            }
        }
        return;
    }
    if (!json_object_is_type(v, json_type_object))
        return;
    if (element_name_equals(v, name)) {
        if (*count == 0)
            *first = v;
        (*count)++;
        return;
    }
    static const char *const keys[] = {"data", "renderingSurfaces", "streamParameters", "displays"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        response_count_named(member(v, keys[i]), name, depth + 1, first, count);
    }
}

static json_object *response_unique_named(json_object *root, const char *name)
{
    json_object *first = NULL;
    int count = 0;
    response_count_named(root, name, 0, &first, &count);
    return count == 1 ? first : NULL;
}

/* ------------------------------------------------------------------------- */
/* procfs helpers: port discovery and port-free proof                        */
/* ------------------------------------------------------------------------- */

struct pid_list {
    long *v;
    size_t n;
    size_t cap;
};

struct inode_list {
    unsigned long long *v;
    size_t n;
    size_t cap;
};

struct native_socket {
    struct native_owner owner;
    unsigned long long inode;
};

static void pid_list_free(struct pid_list *l) { free(l->v); l->v = NULL; l->n = l->cap = 0; }
static void inode_list_free(struct inode_list *l) { free(l->v); l->v = NULL; l->n = l->cap = 0; }

static int pid_list_add(struct pid_list *l, long pid)
{
    for (size_t i = 0; i < l->n; i++) {
        if (l->v[i] == pid)
            return 0;
    }
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        long *v = realloc(l->v, cap * sizeof(*v));
        if (!v)
            return -1;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = pid;
    return 0;
}

static int inode_list_add(struct inode_list *l, unsigned long long ino)
{
    for (size_t i = 0; i < l->n; i++) {
        if (l->v[i] == ino)
            return 0;
    }
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 16;
        unsigned long long *v = realloc(l->v, cap * sizeof(*v));
        if (!v)
            return -1;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = ino;
    return 0;
}

static int inode_list_has(const struct inode_list *l, unsigned long long ino)
{
    for (size_t i = 0; i < l->n; i++) {
        if (l->v[i] == ino)
            return 1;
    }
    return 0;
}

static int read_file_alloc(const char *path, char **out, size_t *out_len, size_t max_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t size = 0, cap = 4096;
    char *buf = NULL;
    for (;;) {
        if (cap > max_len + 1) cap = max_len + 1;
        char *next = realloc(buf, cap);
        if (!next) break;
        buf = next;
        size += fread(buf + size, 1, cap - size, f);
        if (ferror(f) || size > max_len) break;
        if (feof(f)) {
            buf[size] = 0;
            *out = buf;
            *out_len = size;
            fclose(f);
            return 0;
        }
        cap *= 2;
    }
    free(buf);
    fclose(f);
    return -1;
}

static int all_digits(const char *s)
{
    if (!s || !s[0])
        return 0;
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s))
            return 0;
    }
    return 1;
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int contains_bytes(const char *hay, size_t hlen, const char *needle, size_t nlen)
{
    if (nlen == 0 || nlen > hlen)
        return 0;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        if (memcmp(hay + i, needle, nlen) == 0)
            return 1;
    }
    return 0;
}

static int cmdline_matches(const char *proc, long pid, const char *name)
{
    char path[PATH_CAP];
    if (snprintf(path, sizeof(path), "%s/%ld/cmdline", proc, pid) >= (int)sizeof(path))
        return 0;
    char *buf = NULL;
    size_t len = 0;
    if (read_file_alloc(path, &buf, &len, 65536) != 0)
        return 0;
    int match = 0;
    if (len > 0) {
        const char *argv0 = buf;
        size_t argv0_len = strnlen(buf, len);
        char basebuf[512];
        if (argv0_len < sizeof(basebuf)) {
            memcpy(basebuf, argv0, argv0_len);
            basebuf[argv0_len] = '\0';
            if (strcmp(base_name(basebuf), name) == 0)
                match = 2; /* exact argv[0] outranks wrappers and diagnostic arguments */
        }
        if (!match && argv0_len < len) {
            size_t i = argv0_len + 1;
            while (i < len) {
                size_t alen = strnlen(buf + i, len - i);
                if (alen > 0 && contains_bytes(buf + i, alen, name, strlen(name))) {
                    match = 1;
                    break;
                }
                i += alen + 1;
            }
        }
    }
    free(buf);
    return match;
}

static int find_ms_pids(const char *proc, struct pid_list *out)
{
    DIR *d = opendir(proc);
    if (!d)
        return -1;
    int best = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!all_digits(de->d_name))
            continue;
        char *end = NULL;
        errno = 0;
        long pid = strtol(de->d_name, &end, 10);
        if (errno != 0 || !end || *end != '\0' || pid <= 0)
            continue;
        int match = cmdline_matches(proc, pid, MSS_NAME);
        if (!match || match < best) continue;
        if (match > best) out->n = 0;
        best = match;
        if (pid_list_add(out, pid)) {
            closedir(d);
            return -1;
        }
    }
    closedir(d);
    return 0;
}

static int collect_socket_inodes(const char *proc, long pid, struct inode_list *out)
{
    char dirpath[PATH_CAP];
    if (snprintf(dirpath, sizeof(dirpath), "%s/%ld/fd", proc, pid) >= (int)sizeof(dirpath))
        return -1;
    DIR *d = opendir(dirpath);
    if (!d)
        return -1;
    struct dirent *de;
    char path[PATH_CAP];
    char target[256];
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (snprintf(path, sizeof(path), "%s/%s", dirpath, de->d_name) >= (int)sizeof(path))
            continue;
        ssize_t n = readlink(path, target, sizeof(target) - 1);
        if (n <= 0)
            continue;
        target[n] = '\0';
        if (strncmp(target, "socket:[", 8) != 0 || target[n - 1] != ']')
            continue;
        char tmp[64];
        size_t len = (size_t)n - 9;
        if (len == 0 || len >= sizeof(tmp))
            continue;
        memcpy(tmp, target + 8, len);
        tmp[len] = '\0';
        if (!all_digits(tmp))
            continue;
        char *end = NULL;
        errno = 0;
        unsigned long long ino = strtoull(tmp, &end, 10);
        if (errno == 0 && end && *end == '\0')
            (void)inode_list_add(out, ino);
    }
    closedir(d);
    return 0;
}

static int parse_hex_port(const char *s, int *port_out)
{
    const char *colon = strrchr(s, ':');
    if (!colon || !colon[1])
        return 0;
    const char *p = colon + 1;
    unsigned long v = 0;
    for (; *p; p++) {
        unsigned char c = (unsigned char)*p;
        unsigned d;
        if (c >= '0' && c <= '9')
            d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = (unsigned)(c - 'A' + 10);
        else
            return 0;
        v = (v << 4) | d;
        if (v > 65535)
            return 0;
    }
    if (v == 0)
        return 0;
    *port_out = (int)v;
    return 1;
}

enum table_mode { TABLE_COLLECT, TABLE_HAS };

/* Parse one /proc/net/udp{,6} buffer: identify the unique owned socket,
 * or test for one port (inodes == NULL).  Returns 1 if the wanted port matched,
 * 0 otherwise. */
static int parse_udp_table(char *buf, size_t len,
                           const struct inode_list *inodes, int want_port,
                           enum table_mode mode,
                           struct native_socket *sock, int *matched)
{
    size_t pos = 0;
    int hit = 0;
    while (pos < len) {
        char *line = buf + pos;
        char *nl = memchr(line, '\n', len - pos);
        size_t llen = nl ? (size_t)(nl - line) : (len - pos);
        pos += nl ? llen + 1 : llen;
        if (llen == 0)
            continue;
        char *save_end = line + llen;
        char saved = *save_end;
        *save_end = '\0';
        const char *fields[12];
        int nf = 0;
        char *p = line;
        while (*p && nf < 12) {
            while (*p == ' ' || *p == '\t')
                p++;
            if (!*p)
                break;
            fields[nf++] = p;
            while (*p && *p != ' ' && *p != '\t')
                p++;
            if (*p)
                *p++ = '\0';
        }
        if (nf >= 10) {
            /* Header rows have no ':' in field 1. */
            if (strchr(fields[1], ':') != NULL) {
                int port = 0;
                if (parse_hex_port(fields[1], &port)) {
                    if (mode == TABLE_HAS) {
                        if (port == want_port)
                            hit = 1;
                    } else {
                        char *end = NULL;
                        errno = 0;
                        unsigned long long ino = strtoull(fields[9], &end, 10);
                        if (errno == 0 && end && *end == '\0' &&
                            inodes && inode_list_has(inodes, ino)) {
                            if (sock->inode || !ino || copy_str(sock->owner.peer, sizeof(sock->owner.peer), fields[2]))
                                return -1;
                            sock->inode = ino;
                            sock->owner.port = port;
                        }
                    }
                }
            }
        }
        *save_end = saved;
    }
    if (mode == TABLE_HAS && matched)
        *matched = hit;
    return hit;
}

static int load_net_table(const char *proc, const char *name, char **buf, size_t *len)
{
    char path[PATH_CAP];
    char suffix[64];
    if (snprintf(suffix, sizeof(suffix), "/net/%s", name) >= (int)sizeof(suffix))
        return -1;
    if (join_path(path, sizeof(path), proc, suffix) != 0)
        return -1;
    return read_file_alloc(path, buf, len, 4u * 1024u * 1024u);
}

static int process_start(const char *proc, long pid, unsigned long long *started)
{
    char path[PATH_CAP], stat[1024];
    if (snprintf(path, sizeof(path), "%s/%ld/stat", proc, pid) >= (int)sizeof(path)) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char *line = fgets(stat, sizeof(stat), f);
    fclose(f);
    /* comm (field 2) can itself contain spaces and closing parentheses. */
    char *p = line ? strrchr(line, ')') : NULL;
    if (!p) return -1;
    char *save = NULL, *field = strtok_r(p + 1, " ", &save);
    for (int i = 3; field && i < 22; i++) field = strtok_r(NULL, " ", &save);
    if (!field || !all_digits(field)) return -1;
    errno = 0;
    *started = strtoull(field, NULL, 10);
    return errno || !*started ? -1 : 0;
}

static int native_socket(struct native_socket *sock)
{
    const char *proc = proc_root();
    struct pid_list pids = {0};
    struct inode_list inodes = {0};
    struct native_owner *owner = &sock->owner;
    unsigned long long start;
    int rc = -1;
    memset(sock, 0, sizeof(*sock));
    if (find_ms_pids(proc, &pids) || pids.n != 1) goto done;
    owner->pid = pids.v[0];
    if (process_start(proc, owner->pid, &owner->started) ||
        collect_socket_inodes(proc, owner->pid, &inodes) || !inodes.n) goto done;

    const char *tables[] = {"udp6", "udp"};
    for (size_t t = 0; t < sizeof(tables) / sizeof(tables[0]); t++) {
        char *buf = NULL;
        size_t len = 0;
        if (load_net_table(proc, tables[t], &buf, &len) == 0) {
            int result = parse_udp_table(buf, len, &inodes, 0, TABLE_COLLECT, sock, NULL);
            free(buf);
            if (result < 0) goto done;
        }
    }
    if (sock->inode && !process_start(proc, owner->pid, &start) && start == owner->started) rc = 0;
done:
    inode_list_free(&inodes);
    pid_list_free(&pids);
    return rc;
}

int cluster_port(void)
{
    struct native_socket sock;
    return native_socket(&sock) ? -1 : sock.owner.port;
}

int cluster_port_free(int port)
{
    if (port < 1 || port > 65535)
        return 0;
    const char *proc = proc_root();
    const char *tables[] = {"udp6", "udp"};
    int readable = 0;
    int held = 0;
    for (size_t t = 0; t < sizeof(tables) / sizeof(tables[0]); t++) {
        char *buf = NULL;
        size_t len = 0;
        if (load_net_table(proc, tables[t], &buf, &len) == 0) {
            readable++;
            int matched = 0;
            (void)parse_udp_table(buf, len, NULL, port, TABLE_HAS, NULL, &matched);
            if (matched)
                held = 1;
            free(buf);
        }
    }
    if (!readable)
        return 0;
    return held ? 0 : 1;
}

/* ------------------------------------------------------------------------- */
/* interface discovery and endpoint selection                                */
/* ------------------------------------------------------------------------- */

static int dir_exists(const char *path)
{
    DIR *d = opendir(path);
    if (!d)
        return 0;
    closedir(d);
    return 1;
}

static int looks_printable(unsigned char c)
{
    return c >= 0x20 && c <= 0x7e;
}

/* Mimic strings(1) + /^%eth0\.[0-9][0-9]*$/ over the MS-S binary. */
static int scan_binary_iface(const char *path, char *iface, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    unsigned char buf[65536];
    char cand[64];
    size_t cand_len = 0;
    int in_string = 0;
    int found = 0;
    char found_iface[64] = "";
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        for (ssize_t i = 0; i < n; i++) {
            unsigned char c = buf[i];
            if (looks_printable(c)) {
                if (!in_string) {
                    in_string = 1;
                    cand_len = 0;
                }
                if (cand_len < sizeof(cand) - 1)
                    cand[cand_len++] = (char)c;
            } else {
                if (in_string) {
                    cand[cand_len] = '\0';
                    if (strncmp(cand, "%eth0.", 6) == 0) {
                        const char *p = cand + 6;
                        int digits = 0;
                        while (*p >= '0' && *p <= '9') {
                            p++;
                            digits++;
                        }
                        if (digits > 0 && *p == '\0') {
                            copy_str(found_iface, sizeof(found_iface), cand + 1);
                            found = 1;
                        }
                    }
                    in_string = 0;
                    cand_len = 0;
                    if (found)
                        break;
                }
            }
        }
        if (found)
            break;
    }
    if (in_string && !found) {
        cand[cand_len] = '\0';
        if (strncmp(cand, "%eth0.", 6) == 0) {
            const char *p = cand + 6;
            int digits = 0;
            while (*p >= '0' && *p <= '9') {
                p++;
                digits++;
            }
            if (digits > 0 && *p == '\0') {
                copy_str(found_iface, sizeof(found_iface), cand + 1);
                found = 1;
            }
        }
    }
    close(fd);
    if (!found)
        return -1;
    return copy_str(iface, cap, found_iface);
}

static int detect_cluster_iface(char *iface, size_t cap)
{
    const char *sys = sys_root();
    char path[PATH_CAP];
    if (join_path(path, sizeof(path), sys, "/class/net/" DEFAULT_IFACE) == 0 &&
        dir_exists(path)) {
        if (join_path(path, sizeof(path), sys, "/class/net/" DEFAULT_IFACE_ALT) != 0 ||
            !dir_exists(path)) {
            return copy_str(iface, cap, DEFAULT_IFACE);
        }
    }
    if (join_path(path, sizeof(path), sys, "/class/net/" DEFAULT_IFACE_ALT) == 0 &&
        dir_exists(path)) {
        if (join_path(path, sizeof(path), sys, "/class/net/" DEFAULT_IFACE) != 0 ||
            !dir_exists(path)) {
            return copy_str(iface, cap, DEFAULT_IFACE_ALT);
        }
    }

    const char *proc = proc_root();
    struct pid_list pids = {0};
    if (find_ms_pids(proc, &pids) == 0) {
        for (size_t i = 0; i < pids.n; i++) {
            char exe[PATH_CAP];
            if (snprintf(exe, sizeof(exe), "%s/%ld/exe", proc, pids.v[i]) >= (int)sizeof(exe))
                continue;
            if (scan_binary_iface(exe, iface, cap) == 0) {
                pid_list_free(&pids);
                return 0;
            }
        }
    }
    pid_list_free(&pids);

    const char *fallback = env_nonempty("MOI3_HANDOVER_MSS");
    if (!fallback)
        fallback = DEFAULT_MSS_BIN;
    if (scan_binary_iface(fallback, iface, cap) == 0)
        return 0;
    return copy_str(iface, cap, DEFAULT_IFACE);
}

static int valid_endpoint_ip(const char *ip)
{
    if (!ip || !ip[0])
        return 0;
    size_t n = strlen(ip);
    if (n >= 80)
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)ip[i];
        if (!(isalnum(c) || c == ':' || c == '.' || c == '%' || c == '_' || c == '-'))
            return 0;
    }
    if ((ip[0] != 'f' && ip[0] != 'F') || (ip[1] != 'f' && ip[1] != 'F'))
        return 0;
    if (!strchr(ip, ':'))
        return 0;
    return 1;
}

static int stream_port(json_object *v)
{
    long long port;
    if (json_object_is_type(v, json_type_int)) {
        port = json_object_get_int64(v);
    } else {
        const char *s = rsi_string(v);
        if (!s || !all_digits(s)) return 0;
        port = strtoll(s, NULL, 10);
    }
    return port > 0 && port <= 65535 ? (int)port : 0;
}

static int rsi_host_port(char *host, size_t host_cap, int *port)
{
    const char *h = env_nonempty("MOI3_HANDOVER_RSI");
    if (!h)
        h = env_nonempty("MIB3_DLV_RSI");
    if (!h)
        h = DEFAULT_RSI_HOST;
    if (strlen(h) >= host_cap)
        return -1;
    for (const char *p = h; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '.' || c == ':' || c == '-' || c == '[' || c == ']'))
            return -1;
    }
    if (copy_str(host, host_cap, h) != 0)
        return -1;
    int p = DEFAULT_RSI_PORT;
    const char *ps = env_nonempty("MOI3_HANDOVER_RSI_PORT");
    if (!ps)
        ps = env_nonempty("MIB3_DLV_DMP");
    if (ps) {
        if (!all_digits(ps))
            return -1;
        long n = strtol(ps, NULL, 10);
        if (n < 1 || n > 65535)
            return -1;
        p = (int)n;
    }
    *port = p;
    return 0;
}

static long long request_deadline(long long action_deadline)
{
    long long d = mono_ms() + MOI3_HANDOVER_RSI_TIMEOUT_MS;
    return d < action_deadline ? d : action_deadline;
}

static int request(const char *method, const char *path, const char *body,
                   json_object **result, long long deadline)
{
    char host[256];
    int port;
    if (rsi_host_port(host, sizeof(host), &port)) return -1;
    return rsi_request(host, port, method, path, body, request_deadline(deadline),
                       RESPONSE_CAP, result);
}

static int rsi_get_json(const char *path, json_object **out, long long deadline)
{
    return request("GET", path, NULL, out, deadline);
}

static int rsi_simple(const char *method, const char *path, const char *body, long long deadline)
{
    return request(method, path, body, NULL, deadline);
}

/* ------------------------------------------------------------------------- */
/* surface / display / streamParameters validation                           */
/* ------------------------------------------------------------------------- */

/* A matching slot must not overrule a conflicting display, and one good
 * field must not mask another resource's id or URI. A foreign surface only
 * needs one claim on the native display to veto a mutation. */
static int reference(json_object *ref, const char *name, const char *uri, int any)
{
    if (!ref) return 0;
    const char *id = strrchr(uri, '/') + 1; /* validated collection URI */
    const char *s = rsi_string(ref);
    if (s) return !strcmp(s, uri) || !strcmp(s, id) || !strcmp(s, name);
    if (!json_object_is_type(ref, json_type_object)) return 0;
    const char *keys[] = {"id", "name", "uri"};
    const char *values[] = {id, name, uri};
    int matched = 0;
    for (int i = 0; i < 3; ++i) {
        json_object *v;
        if (!json_object_object_get_ex(ref, keys[i], &v)) continue;
        s = rsi_string(v);
        if (s && !strcmp(s, values[i])) {
            if (any) return 1;
            matched = 1;
        } else if (!any) return 0;
    }
    return matched;
}

struct route {
    char display[URI_CAP], stream[URI_CAP], surface[URI_CAP];
    int linked;
};

static const char *resource_path(json_object *el, const char *collection)
{
    const char *uri = string_field(el, "uri");
    if (!valid_uri(uri, collection)) return NULL;
    json_object *value;
    if (json_object_object_get_ex(el, "id", &value)) {
        const char *id = rsi_string(value);
        if (!id || strcmp(id, strrchr(uri, '/') + 1)) return NULL;
    }
    return uri;
}

static int resource_uri(const char *collection, const char *name, char *uri, long long deadline)
{
    char path[96];
    snprintf(path, sizeof(path), "/displaymanagement/%s", collection);
    json_object *root;
    if (rsi_get_json(path, &root, deadline)) return -1;
    json_object *el = unique_named(response_list(root, collection), name, 0);
    const char *u = resource_path(el, collection);
    int rc = u ? copy_str(uri, URI_CAP, u) : -1;
    json_object_put(root);
    return rc;
}

/* Missing/empty streamParameters is a parked surface. Any other value must
 * identify the actual native stream, including on idempotent crash recovery. */
static int native_surface(struct route *r, json_object *el)
{
    const char *uri = resource_path(el, "renderingSurfaces");
    if (!uri || !reference(member(el, "display"), NAV_DISPLAY_NAME, r->display, 0) ||
        !optional_identifier(el, "internalIdentifier", 33) ||
        !optional_identifier(el, "width", 1280) || !optional_identifier(el, "height", 480)) return -1;
    if (r->surface[0] && strcmp(r->surface, uri)) return -1;
    if (copy_str(r->surface, sizeof(r->surface), uri)) return -1;
    json_object *sp = member(el, "streamParameters");
    r->linked = sp && !(json_object_is_type(sp, json_type_string) && !json_object_get_string_len(sp)) &&
                !(json_object_is_type(sp, json_type_object) && !json_object_object_length(sp)) &&
                !(json_object_is_type(sp, json_type_array) && !json_object_array_length(sp));
    return r->linked && !reference(sp, NAV_STREAM_NAME, r->stream, 0) ? -1 : 0;
}

static int route_read(struct route *r, long long deadline)
{
    json_object *root;
    memset(r, 0, sizeof(*r));
    if (resource_uri("displays", NAV_DISPLAY_NAME, r->display, deadline) ||
        resource_uri("streamParameters", NAV_STREAM_NAME, r->stream, deadline) ||
        rsi_get_json("/displaymanagement/renderingSurfaces", &root, deadline)) return -1;
    json_object *list = response_list(root, "renderingSurfaces");
    int rc = -1;
    if (!list) goto done;
    size_t count = json_object_array_length(list);
    for (size_t i = 0; i < count; ++i) {
        json_object *el = json_object_array_get_idx(list, i);
        if (!json_object_is_type(el, json_type_object)) goto done;
        if (element_name_equals(el, NAV_SURFACE_NAME)) {
            if (r->surface[0] || native_surface(r, el)) goto done;
        } else if (identifier_is(member(el, "internalIdentifier"), 33) ||
                   reference(member(el, "display"), NAV_DISPLAY_NAME, r->display, 1)) goto done;
    }
    rc = 0;
done:
    json_object_put(root);
    return rc;
}

static int readback(struct route *r, long long deadline)
{
    json_object *root;
    if (rsi_get_json(r->surface, &root, deadline)) return -1;
    json_object *el = response_unique_named(root, NAV_SURFACE_NAME);
    int rc = el ? native_surface(r, el) : -1;
    json_object_put(root);
    return rc;
}

/* Revalidate before destructive fallback and after asynchronous MS-S events. */
static int unchanged(const struct route *r, long long deadline)
{
    struct route current;
    return !route_read(&current, deadline) && !strcmp(current.surface, r->surface) &&
           !strcmp(current.stream, r->stream) && !strcmp(current.display, r->display) && current.linked == r->linked;
}

/* ------------------------------------------------------------------------- */
/* public operations                                                         */
/* ------------------------------------------------------------------------- */

int cluster_endpoint(struct endpoint *out)
{
    if (!out)
        return -1;
    long long deadline = mono_ms() + MOI3_HANDOVER_ENDPOINT_DEADLINE_MS;

    char ip[96] = "";
    int port = 0;
    json_object *root;
    if (rsi_get_json("/displaymanagement/streamParameters", &root, deadline) == 0) {
        json_object *sp = unique_named(response_list(root, "streamParameters"), NAV_STREAM_NAME, 1);
        const char *v = string_field(sp, "ipAddress");
        if (!v || !v[0]) v = string_field(sp, "ip");
        if (valid_endpoint_ip(v)) (void)copy_str(ip, sizeof(ip), v);
        port = stream_port(member(sp, "port"));
        json_object_put(root);
    }

    if (strchr(ip, '%')) {
        if (copy_str(out->dst, sizeof(out->dst), ip)) return -1;
    } else {
        char iface[64];
        if (detect_cluster_iface(iface, sizeof(iface)) != 0)
            (void)copy_str(iface, sizeof(iface), DEFAULT_IFACE);
        int n = snprintf(out->dst, sizeof(out->dst), "%s%%%s", ip[0] ? ip : DEFAULT_GROUP_DST, iface);
        if (n < 0 || (size_t)n >= sizeof(out->dst)) return -1;
    }
    out->port = port ? port : DEFAULT_GROUP_PORT;
    return ip[0] && port ? 0 : 1;
}

/* Only delete after a positive readback of the same, unchanged surface.
 * A timeout, a malformed response or a competing owner is not a refusal. */
static int remove_native(struct route *r, long long deadline)
{
    if (!unchanged(r, deadline) || rsi_simple("DELETE", r->surface, NULL, deadline) ||
        route_read(r, deadline) || r->surface[0]) return -1;
    return 0;
}

static int park_native(struct route *r, long long deadline)
{
    if (!r->linked) return 0;
    (void)rsi_simple("POST", r->surface, "{\"streamParameters\":{}}", deadline);
    if (readback(r, deadline)) return -1;
    return r->linked ? remove_native(r, deadline) : 0;
}

static int link_native(struct route *r, long long deadline)
{
    if (r->linked) return 0;
    char body[URI_CAP * 2 + 256];
    if (r->surface[0]) {
        snprintf(body, sizeof(body), "{\"streamParameters\":\"%s\"}", r->stream);
        (void)rsi_simple("POST", r->surface, body, deadline);
        if (readback(r, deadline)) return -1;
        if (r->linked) return 0;
        if (remove_native(r, deadline)) return -1;
    }
    snprintf(body, sizeof(body),
             "{\"name\":\"%s\",\"display\":\"%s\",\"streamParameters\":\"%s\","
             "\"topLeftX\":0,\"topLeftY\":0,\"width\":1280,\"height\":480}",
             NAV_SURFACE_NAME, r->display, r->stream);
    if (rsi_simple("POST", "/displaymanagement/renderingSurfaces", body, deadline) ||
        route_read(r, deadline) || !r->linked) return -1;
    return 0;
}

int cluster_park(int port, int (*journal)(const struct native_owner *))
{
    long long deadline = mono_ms() + MOI3_HANDOVER_PARK_DEADLINE_MS;
    struct route route;
    struct native_socket sock;
    if (route_read(&route, deadline) || native_socket(&sock) || sock.owner.port != port ||
        journal(&sock.owner)) return -1;
    return park_native(&route, deadline);
}

#ifndef MOI3_SHARE_WAIT_MS
#define MOI3_SHARE_WAIT_MS 3000
#endif

static int recovered_socket(const struct native_owner *parked, struct native_socket *sock)
{
    if (native_socket(sock)) return 0;
    const struct native_owner *now = &sock->owner;
    if (now->port == parked->port) return 1;
    /* Never infer a restart from a free port or a matching command-line argument.
     * A recycled PID is a replacement only with a later kernel start time. */
    if (!parked->pid || now->started <= parked->started || strcmp(now->peer, parked->peer) ||
        !cluster_port_free(parked->port)) return 0;
    char path[PATH_CAP], exe[PATH_CAP];
    if (snprintf(path, sizeof(path), "%s/%ld/exe", proc_root(), now->pid) >= (int)sizeof(path)) return 0;
    ssize_t n = readlink(path, exe, sizeof(exe));
    return n == (ssize_t)strlen(DEFAULT_MSS_BIN) && !memcmp(exe, DEFAULT_MSS_BIN, n);
}

static int wait_native(const struct native_owner *parked, struct native_socket *sock, long long until)
{
    while (mono_ms() < until) {
        if (recovered_socket(parked, sock)) return 0;
        poll(NULL, 0, 50);
    }
    return -1;
}

int cluster_restore(const struct native_owner *parked)
{
    long long deadline = mono_ms() + MOI3_HANDOVER_RESTORE_DEADLINE_MS;
    struct route route;
    struct native_socket before, after;
    if (route_read(&route, deadline) || link_native(&route, deadline)) return -1;
    long long fast = mono_ms() + MOI3_SHARE_WAIT_MS;
    if (wait_native(parked, &before, fast < deadline ? fast : deadline)) {
        if (!unchanged(&route, deadline) || !cluster_port_free(parked->port) ||
            deadline - mono_ms() < 2 * MOI3_HANDOVER_RSI_TIMEOUT_MS + 1100) return -1;
        /* A timed-out POST may have taken effect. Always send the rising edge
         * in a different realtime second (MS-S latches at one-second resolution). */
        (void)rsi_simple("POST", route.stream, "{\"resync\":false}", deadline);
        time_t second = time(NULL);
        long long limit = mono_ms() + 1050;
        while (time(NULL) == second && mono_ms() < limit) poll(NULL, 0, 10);
        (void)rsi_simple("POST", route.stream, "{\"resync\":true}", deadline);
        if (wait_native(parked, &before, deadline)) return -1;
    }
    if (!unchanged(&route, deadline) || !recovered_socket(parked, &after)) return -1;
    return before.owner.pid == after.owner.pid && before.owner.started == after.owner.started &&
           before.owner.port == after.owner.port && before.inode == after.inode ? 0 : -1;
}
