/*
 * Path B native cluster handover (MU1940), C11/glibc implementation.
 *
 * Ported from the working Path B control plane in
 * hmiplus-mu1940-carplay overlay/HMI+/system/cluster/src/control:
 *   deliver_ctl.sh  (handover_park / handover_back / nav_sp_state / nav_reattach,
 *                    exact element names, readback-before-fallback rules)
 *   pathb_daemon.sh (discover_cluster_endpoint / detect_cluster_iface / port_free)
 *   pathb/msport.py (multi-screen-server UDP source-port discovery)
 *
 * Only Path B is implemented: no Path A "test" surface, no decode/presenter,
 * no AirPlay, no service restart. Mutations are confined to the native
 * renderingSurface and its stream's resync control. Only a validated, unchanged
 * native surface can be deleted as a fallback.
 *
 * Credit: Path B design and field semantics from the hmiplus-mu1940-carplay /
 * moi3-mu1940-carplay-alt-screen projects (deliver_ctl.sh, pathb_daemon.sh,
 * msport.py).
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "handover.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define NAV_SURFACE_NAME "navi-kombi-renderingsurface"
#define NAV_DISPLAY_NAME "navi-kombi-display"
#define NAV_STREAM_NAME  "navi-kombi-streamparameters"
#define NAV_SURFACE_SLOT "33"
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

static long long mono_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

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

static int valid_path_chars(const char *s, size_t maxlen)
{
    size_t n = 0;
    if (!s || !s[0])
        return 0;
    for (; s[n]; n++) {
        unsigned char c = (unsigned char)s[n];
        if (!(isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-'))
            return 0;
        if (n >= maxlen)
            return 0;
    }
    return 1;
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

/* ------------------------------------------------------------------------- */
/* minimal JSON DOM parser (no external dependency)                          */
/* ------------------------------------------------------------------------- */

enum jtype {
    J_NULL,
    J_BOOL,
    J_INT,
    J_NUM,
    J_STR,
    J_ARR,
    J_OBJ
};

struct jval {
    enum jtype type;
    long long ival;
    int bval;
    char *s;
    struct jval **items;
    char **keys;
    size_t n;
    size_t cap;
};

struct jparser {
    const char *p;
    const char *end;
    int depth;
};

static void jval_free(struct jval *v)
{
    if (!v)
        return;
    if (v->type == J_STR) {
        free(v->s);
    } else if (v->type == J_ARR || v->type == J_OBJ) {
        for (size_t i = 0; i < v->n; i++) {
            if (v->keys)
                free(v->keys[i]);
            jval_free(v->items[i]);
        }
        free(v->keys);
        free(v->items);
    }
    free(v);
}

static struct jval *jval_new(enum jtype t)
{
    struct jval *v = calloc(1, sizeof(*v));
    if (v)
        v->type = t;
    return v;
}

static int jval_append(struct jval *parent, char *key, struct jval *child)
{
    if (parent->n == parent->cap) {
        size_t cap = parent->cap ? parent->cap * 2 : 8;
        struct jval **items = realloc(parent->items, cap * sizeof(*items));
        if (!items)
            return -1;
        parent->items = items;
        if (parent->type == J_OBJ) {
            char **keys = realloc(parent->keys, cap * sizeof(*keys));
            if (!keys)
                return -1;
            parent->keys = keys;
        }
        parent->cap = cap;
    }
    parent->items[parent->n] = child;
    if (parent->type == J_OBJ)
        parent->keys[parent->n] = key;
    parent->n++;
    return 0;
}

static void jskip_ws(struct jparser *ps)
{
    while (ps->p < ps->end) {
        unsigned char c = (unsigned char)*ps->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            ps->p++;
        else
            break;
    }
}

struct sbuf {
    char *p;
    size_t n;
    size_t cap;
};

static int sb_putc(struct sbuf *b, char c)
{
    if (b->n + 2 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 32;
        char *p = realloc(b->p, cap);
        if (!p)
            return -1;
        b->p = p;
        b->cap = cap;
    }
    b->p[b->n++] = c;
    b->p[b->n] = '\0';
    return 0;
}

static int sb_put(struct sbuf *b, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (sb_putc(b, s[i]) != 0)
            return -1;
    }
    return 0;
}

static int sb_utf8(struct sbuf *b, unsigned cp)
{
    char out[4];
    size_t n = 0;
    if (cp <= 0x7f) {
        out[n++] = (char)cp;
    } else if (cp <= 0x7ff) {
        out[n++] = (char)(0xc0 | (cp >> 6));
        out[n++] = (char)(0x80 | (cp & 0x3f));
    } else if (cp <= 0xffff) {
        out[n++] = (char)(0xe0 | (cp >> 12));
        out[n++] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[n++] = (char)(0x80 | (cp & 0x3f));
    } else {
        out[n++] = (char)(0xf0 | (cp >> 18));
        out[n++] = (char)(0x80 | ((cp >> 12) & 0x3f));
        out[n++] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[n++] = (char)(0x80 | (cp & 0x3f));
    }
    return sb_put(b, out, n);
}

static int hex4(const char *p, const char *end, unsigned *out)
{
    if (end - p < 4)
        return -1;
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p[i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v |= (unsigned)(c - 'A' + 10);
        else
            return -1;
    }
    *out = v;
    return 0;
}

static int jparse_string_raw(struct jparser *ps, char **out)
{
    if (ps->p >= ps->end || *ps->p != '"')
        return -1;
    ps->p++;
    struct sbuf b = {0};
    if (sb_putc(&b, '\0') != 0)
        return -1;
    b.n = 0;
    while (ps->p < ps->end) {
        unsigned char c = (unsigned char)*ps->p++;
        if (c == '"') {
            if (!b.p)
                return -1;
            b.p[b.n] = '\0';
            *out = b.p;
            return 0;
        }
        if (c < 0x20) {
            free(b.p);
            return -1;
        }
        if (c != '\\') {
            if (sb_putc(&b, (char)c) != 0) {
                free(b.p);
                return -1;
            }
            continue;
        }
        if (ps->p >= ps->end) {
            free(b.p);
            return -1;
        }
        char e = *ps->p++;
        switch (e) {
        case '"': case '\\': case '/':
            if (sb_putc(&b, e) != 0) { free(b.p); return -1; }
            break;
        case 'b': if (sb_putc(&b, '\b') != 0) { free(b.p); return -1; } break;
        case 'f': if (sb_putc(&b, '\f') != 0) { free(b.p); return -1; } break;
        case 'n': if (sb_putc(&b, '\n') != 0) { free(b.p); return -1; } break;
        case 'r': if (sb_putc(&b, '\r') != 0) { free(b.p); return -1; } break;
        case 't': if (sb_putc(&b, '\t') != 0) { free(b.p); return -1; } break;
        case 'u': {
            unsigned cp = 0;
            if (hex4(ps->p, ps->end, &cp) != 0) { free(b.p); return -1; }
            ps->p += 4;
            if (cp >= 0xd800 && cp <= 0xdbff && ps->end - ps->p >= 6 &&
                ps->p[0] == '\\' && ps->p[1] == 'u') {
                unsigned lo = 0;
                if (hex4(ps->p + 2, ps->end, &lo) != 0 || lo < 0xdc00 || lo > 0xdfff) {
                    free(b.p);
                    return -1;
                }
                ps->p += 6;
                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
            }
            if (sb_utf8(&b, cp) != 0) { free(b.p); return -1; }
            break;
        }
        default:
            free(b.p);
            return -1;
        }
    }
    free(b.p);
    return -1;
}

static struct jval *jparse_value(struct jparser *ps);

static int jparse_number(struct jparser *ps, struct jval **out)
{
    const char *start = ps->p;
    int neg = 0, is_int = 1;
    unsigned long long mag = 0;
    int overflow = 0;
    if (ps->p < ps->end && *ps->p == '-') {
        neg = 1;
        ps->p++;
    }
    if (ps->p >= ps->end || !isdigit((unsigned char)*ps->p))
        return -1;
    while (ps->p < ps->end && isdigit((unsigned char)*ps->p)) {
        unsigned d = (unsigned)(*ps->p - '0');
        if (mag > (ULLONG_MAX - d) / 10ULL)
            overflow = 1;
        else
            mag = mag * 10ULL + d;
        ps->p++;
    }
    if (ps->p < ps->end && *ps->p == '.') {
        is_int = 0;
        ps->p++;
        if (ps->p >= ps->end || !isdigit((unsigned char)*ps->p))
            return -1;
        while (ps->p < ps->end && isdigit((unsigned char)*ps->p))
            ps->p++;
    }
    if (ps->p < ps->end && (*ps->p == 'e' || *ps->p == 'E')) {
        is_int = 0;
        ps->p++;
        if (ps->p < ps->end && (*ps->p == '+' || *ps->p == '-'))
            ps->p++;
        if (ps->p >= ps->end || !isdigit((unsigned char)*ps->p))
            return -1;
        while (ps->p < ps->end && isdigit((unsigned char)*ps->p))
            ps->p++;
    }
    struct jval *v = jval_new(is_int ? J_INT : J_NUM);
    if (!v)
        return -1;
    if (is_int && !overflow) {
        if (neg) {
            if (mag > (unsigned long long)LLONG_MAX + 1ULL)
                v->type = J_NUM;
            else if (mag == (unsigned long long)LLONG_MAX + 1ULL)
                v->ival = LLONG_MIN;
            else
                v->ival = -(long long)mag;
        } else if (mag > (unsigned long long)LLONG_MAX) {
            v->type = J_NUM;
        } else {
            v->ival = (long long)mag;
        }
    } else {
        v->type = J_NUM;
    }
    (void)start;
    *out = v;
    return 0;
}

static struct jval *jparse_value(struct jparser *ps)
{
    jskip_ws(ps);
    if (ps->p >= ps->end || ps->depth > 64)
        return NULL;
    char c = *ps->p;
    if (c == '"') {
        char *s = NULL;
        if (jparse_string_raw(ps, &s) != 0)
            return NULL;
        struct jval *v = jval_new(J_STR);
        if (!v) {
            free(s);
            return NULL;
        }
        v->s = s;
        return v;
    }
    if (c == '{' || c == '[') {
        int is_obj = (c == '{');
        ps->p++;
        ps->depth++;
        struct jval *v = jval_new(is_obj ? J_OBJ : J_ARR);
        if (!v) {
            ps->depth--;
            return NULL;
        }
        jskip_ws(ps);
        char close = is_obj ? '}' : ']';
        if (ps->p < ps->end && *ps->p == close) {
            ps->p++;
            ps->depth--;
            return v;
        }
        for (;;) {
            char *key = NULL;
            if (is_obj) {
                jskip_ws(ps);
                if (jparse_string_raw(ps, &key) != 0) {
                    jval_free(v);
                    ps->depth--;
                    return NULL;
                }
                jskip_ws(ps);
                if (ps->p >= ps->end || *ps->p != ':') {
                    free(key);
                    jval_free(v);
                    ps->depth--;
                    return NULL;
                }
                ps->p++;
            }
            struct jval *child = jparse_value(ps);
            if (!child) {
                free(key);
                jval_free(v);
                ps->depth--;
                return NULL;
            }
            if (jval_append(v, key, child) != 0) {
                free(key);
                jval_free(child);
                jval_free(v);
                ps->depth--;
                return NULL;
            }
            jskip_ws(ps);
            if (ps->p >= ps->end) {
                jval_free(v);
                ps->depth--;
                return NULL;
            }
            if (*ps->p == ',') {
                ps->p++;
                continue;
            }
            if (*ps->p == close) {
                ps->p++;
                ps->depth--;
                return v;
            }
            jval_free(v);
            ps->depth--;
            return NULL;
        }
    }
    if (c == 't' && ps->end - ps->p >= 4 && memcmp(ps->p, "true", 4) == 0) {
        ps->p += 4;
        struct jval *v = jval_new(J_BOOL);
        if (v)
            v->bval = 1;
        return v;
    }
    if (c == 'f' && ps->end - ps->p >= 5 && memcmp(ps->p, "false", 5) == 0) {
        ps->p += 5;
        struct jval *v = jval_new(J_BOOL);
        return v;
    }
    if (c == 'n' && ps->end - ps->p >= 4 && memcmp(ps->p, "null", 4) == 0) {
        ps->p += 4;
        return jval_new(J_NULL);
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        struct jval *v = NULL;
        if (jparse_number(ps, &v) != 0)
            return NULL;
        return v;
    }
    return NULL;
}

static struct jval *jparse(const char *text, size_t len)
{
    struct jparser ps = {text, text + len, 0};
    struct jval *v = jparse_value(&ps);
    if (!v)
        return NULL;
    jskip_ws(&ps);
    if (ps.p != ps.end) {
        jval_free(v);
        return NULL;
    }
    return v;
}

static const struct jval *jget(const struct jval *o, const char *key)
{
    if (!o || o->type != J_OBJ)
        return NULL;
    for (size_t i = 0; i < o->n; i++) {
        if (o->keys && o->keys[i] && strcmp(o->keys[i], key) == 0)
            return o->items[i];
    }
    return NULL;
}

static const char *jstr(const struct jval *v)
{
    return (v && v->type == J_STR) ? v->s : NULL;
}

static const char *jstr_field(const struct jval *o, const char *key)
{
    return jstr(jget(o, key));
}

static int j_identifier_is(const struct jval *v, int want)
{
    if (!v)
        return 0;
    if (v->type == J_INT)
        return v->ival == (long long)want;
    if (v->type == J_STR && v->s) {
        char *end = NULL;
        errno = 0;
        long n = strtol(v->s, &end, 10);
        return errno == 0 && end && *end == '\0' && n == want;
    }
    return 0;
}

/* Find a named resource in a collection response.  Responses seen on the unit
 * are either a top-level array, {"status":...,"<collection>":[...]}, or
 * {"status":...,"data":[...]} (and the data wrapper may be an object). */
static const struct jval *response_list(const struct jval *root, const char *collection)
{
    if (!root)
        return NULL;
    if (root->type == J_ARR)
        return root;
    if (root->type != J_OBJ)
        return NULL;
    const struct jval *v = jget(root, collection);
    if (v && v->type == J_ARR)
        return v;
    v = jget(root, "data");
    if (v && v->type == J_ARR)
        return v;
    if (v && v->type == J_OBJ) {
        const struct jval *u = jget(v, collection);
        if (u && u->type == J_ARR)
            return u;
    }
    return NULL;
}

static int element_name_equals(const struct jval *el, const char *name)
{
    if (!el || el->type != J_OBJ)
        return 0;
    const char *n = jstr_field(el, "name");
    return n && strcmp(n, name) == 0;
}

static int find_unique_named(const struct jval *list, const char *name,
                             int allow_id_fallback, const struct jval **out)
{
    *out = NULL;
    if (!list || list->type != J_ARR)
        return -1;
    int count = 0;
    const struct jval *found = NULL;
    for (size_t i = 0; i < list->n; i++) {
        const struct jval *el = list->items[i];
        if (el && el->type == J_OBJ && element_name_equals(el, name)) {
            count++;
            found = el;
        }
    }
    if (count == 0 && allow_id_fallback) {
        for (size_t i = 0; i < list->n; i++) {
            const struct jval *el = list->items[i];
            if (el && el->type == J_OBJ) {
                const char *n = jstr_field(el, "name");
                if (n && n[0])
                    continue; /* a present, different name is not an exact match */
                const char *id = jstr_field(el, "id");
                if (id && strcmp(id, name) == 0) {
                    count++;
                    found = el;
                }
            }
        }
    }
    if (count != 1)
        return count > 1 ? -2 : 1;
    *out = found;
    return 0;
}

/* Count exact-name objects in a single-resource response wrapper. */
static void response_count_named(const struct jval *v, const char *name,
                                 int depth, const struct jval **first, int *count)
{
    if (!v || depth > 6 || *count > 1)
        return;
    if (v->type == J_ARR) {
        for (size_t i = 0; i < v->n; i++) {
            const struct jval *el = v->items[i];
            if (el && el->type == J_OBJ && element_name_equals(el, name)) {
                if (*count == 0)
                    *first = el;
                (*count)++;
                if (*count > 1)
                    return;
            }
        }
        return;
    }
    if (v->type != J_OBJ)
        return;
    if (element_name_equals(v, name)) {
        if (*count == 0)
            *first = v;
        (*count)++;
        return;
    }
    static const char *const keys[] = {"data", "renderingSurfaces", "streamParameters", "displays"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const struct jval *child = jget(v, keys[i]);
        if (child && (child->type == J_ARR || child->type == J_OBJ))
            response_count_named(child, name, depth + 1, first, count);
    }
}

static int response_unique_named(const struct jval *root, const char *name,
                                 const struct jval **out)
{
    *out = NULL;
    const struct jval *first = NULL;
    int count = 0;
    response_count_named(root, name, 0, &first, &count);
    if (count != 1)
        return -1;
    *out = first;
    return 0;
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

struct port_list {
    int *v;
    size_t n;
    size_t cap;
};

static void pid_list_free(struct pid_list *l) { free(l->v); l->v = NULL; l->n = l->cap = 0; }
static void inode_list_free(struct inode_list *l) { free(l->v); l->v = NULL; l->n = l->cap = 0; }
static void port_list_free(struct port_list *l) { free(l->v); l->v = NULL; l->n = l->cap = 0; }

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

static int port_list_add(struct port_list *l, int port)
{
    for (size_t i = 0; i < l->n; i++) {
        if (l->v[i] == port)
            return 0;
    }
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        int *v = realloc(l->v, cap * sizeof(*v));
        if (!v)
            return -1;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = port;
    return 0;
}

static int read_file_alloc(const char *path, char **out, size_t *out_len, size_t max_len)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    struct sbuf b = {0};
    char buf[4096];
    int rc = -1;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            goto done;
        }
        if (n == 0)
            break;
        if (b.n + (size_t)n > max_len)
            goto done;
        if (sb_put(&b, buf, (size_t)n) != 0)
            goto done;
    }
    if (!b.p) {
        b.p = malloc(1);
        if (!b.p)
            goto done;
        b.p[0] = '\0';
    }
    *out = b.p;
    *out_len = b.n;
    b.p = NULL;
    rc = 0;
done:
    free(b.p);
    close(fd);
    return rc;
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
                match = 1;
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
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!all_digits(de->d_name))
            continue;
        char *end = NULL;
        errno = 0;
        long pid = strtol(de->d_name, &end, 10);
        if (errno != 0 || !end || *end != '\0' || pid <= 0)
            continue;
        if (cmdline_matches(proc, pid, MSS_NAME))
            (void)pid_list_add(out, pid);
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

/* Parse one /proc/net/udp{,6} buffer: collect local ports for requested inodes,
 * or test for one port (inodes == NULL).  Returns 1 if the wanted port matched,
 * 0 otherwise. */
static int parse_udp_table(char *buf, size_t len,
                           const struct inode_list *inodes, int want_port,
                           enum table_mode mode,
                           struct port_list *ports, int *matched)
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
                            if (ports)
                                (void)port_list_add(ports, port);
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

int cluster_port(void)
{
    const char *proc = proc_root();
    struct pid_list pids = {0};
    struct inode_list inodes = {0};
    struct port_list ports = {0};
    int rc = -1;

    if (find_ms_pids(proc, &pids) != 0)
        goto done;
    if (pids.n == 0)
        goto done;
    for (size_t i = 0; i < pids.n; i++)
        (void)collect_socket_inodes(proc, pids.v[i], &inodes);
    if (inodes.n == 0)
        goto done;

    const char *tables[] = {"udp6", "udp"};
    for (size_t t = 0; t < sizeof(tables) / sizeof(tables[0]); t++) {
        char *buf = NULL;
        size_t len = 0;
        if (load_net_table(proc, tables[t], &buf, &len) == 0) {
            (void)parse_udp_table(buf, len, &inodes, 0, TABLE_COLLECT, &ports, NULL);
            free(buf);
        }
    }
    if (ports.n == 1)
        rc = ports.v[0];

done:
    port_list_free(&ports);
    inode_list_free(&inodes);
    pid_list_free(&pids);
    return rc;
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

static int jval_port(const struct jval *v, int *port)
{
    if (!v)
        return 0;
    if (v->type == J_INT) {
        if (v->ival < 1 || v->ival > 65535)
            return 0;
        *port = (int)v->ival;
        return 1;
    }
    if (v->type == J_STR && v->s && all_digits(v->s)) {
        char *end = NULL;
        errno = 0;
        long n = strtol(v->s, &end, 10);
        if (errno == 0 && end && *end == '\0' && n >= 1 && n <= 65535) {
            *port = (int)n;
            return 1;
        }
    }
    return 0;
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

/* ------------------------------------------------------------------------- */
/* bounded localhost RSI HTTP transport (glibc sockets, no child process)    */
/* ------------------------------------------------------------------------- */

static const char *find_bytes(const char *hay, size_t hlen, const char *needle, size_t nlen)
{
    if (!hay || !needle || nlen == 0 || nlen > hlen)
        return NULL;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        if (memcmp(hay + i, needle, nlen) == 0)
            return hay + i;
    }
    return NULL;
}

static int send_all_deadline(int fd, const char *buf, size_t len, long long deadline)
{
    size_t off = 0;
    while (off < len) {
        long long rem = deadline - mono_ms();
        if (rem <= 0)
            return -1;
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, (int)(rem > INT_MAX ? INT_MAX : rem));
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (pr == 0)
            return -1;
#ifdef MSG_NOSIGNAL
        ssize_t n = send(fd, buf + off, len - off, MSG_NOSIGNAL);
#else
        ssize_t n = send(fd, buf + off, len - off, 0);
#endif
        if (n > 0) {
            off += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        } else {
            return -1;
        }
    }
    return 0;
}

static int connect_deadline(const char *host, int port, long long deadline)
{
    char hbuf[256];
    if (host[0] == '[') {
        size_t n = strlen(host);
        if (n < 3 || host[n - 1] != ']')
            return -1;
        if (n - 2 >= sizeof(hbuf))
            return -1;
        memcpy(hbuf, host + 1, n - 2);
        hbuf[n - 2] = '\0';
    } else {
        if (copy_str(hbuf, sizeof(hbuf), host) != 0)
            return -1;
    }
    char pstr[16];
    if (snprintf(pstr, sizeof(pstr), "%d", port) >= (int)sizeof(pstr))
        return -1;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct addrinfo *res = NULL;
    if (getaddrinfo(hbuf, pstr, &hints, &res) != 0 || !res)
        return -1;
    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0)
            continue;
        int fl = fcntl(s, F_GETFL, 0);
        if (fl < 0 || fcntl(s, F_SETFL, fl | O_NONBLOCK) < 0) {
            close(s);
            continue;
        }
#ifndef MSG_NOSIGNAL
#ifdef SO_NOSIGPIPE
        int one = 1;
        (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#endif
        int ok = 0;
        int r = connect(s, ai->ai_addr, ai->ai_addrlen);
        if (r == 0) {
            ok = 1;
        } else if (errno == EINPROGRESS) {
            for (;;) {
                long long rem = deadline - mono_ms();
                if (rem <= 0)
                    break;
                struct pollfd pfd;
                pfd.fd = s;
                pfd.events = POLLOUT | POLLERR | POLLHUP;
                pfd.revents = 0;
                int pr = poll(&pfd, 1, (int)(rem > INT_MAX ? INT_MAX : rem));
                if (pr < 0) {
                    if (errno == EINTR)
                        continue;
                    break;
                }
                if (pr == 0)
                    break;
                int soerr = 0;
                socklen_t slen = sizeof(soerr);
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &slen) == 0 && soerr == 0)
                    ok = 1;
                break;
            }
        }
        if (ok) {
            fd = s;
            break;
        }
        close(s);
        if (mono_ms() >= deadline)
            break;
    }
    freeaddrinfo(res);
    return fd;
}

static int decode_chunked(const char *raw, size_t rawlen, struct sbuf *out)
{
    out->n = 0;
    if (out->p)
        out->p[0] = '\0';
    size_t pos = 0;
    while (pos < rawlen) {
        const char *line = raw + pos;
        const char *crlf = find_bytes(line, rawlen - pos, "\r\n", 2);
        if (!crlf)
            return 0; /* need more */
        size_t linelen = (size_t)(crlf - line);
        size_t i = 0;
        while (i < linelen && (line[i] == ' ' || line[i] == '\t'))
            i++;
        unsigned long long chunk = 0;
        int digits = 0;
        while (i < linelen && isxdigit((unsigned char)line[i])) {
            char c = line[i++];
            unsigned d;
            if (c >= '0' && c <= '9')
                d = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                d = (unsigned)(c - 'a' + 10);
            else
                d = (unsigned)(c - 'A' + 10);
            if (chunk > (RESPONSE_CAP - d) / 16ULL)
                return -1;
            chunk = chunk * 16ULL + d;
            digits++;
        }
        while (i < linelen && (line[i] == ' ' || line[i] == '\t'))
            i++;
        if (digits == 0 || (i < linelen && line[i] != ';'))
            return -1;
        pos += linelen + 2;
        if (chunk == 0) {
            if (rawlen - pos >= 2 && raw[pos] == '\r' && raw[pos + 1] == '\n')
                return 1;
            if (find_bytes(raw + pos, rawlen - pos, "\r\n\r\n", 4) != NULL)
                return 1;
            return 0; /* trailers incomplete */
        }
        if (chunk > (unsigned long long)(rawlen - pos))
            return 0;
        if (rawlen - pos < (size_t)chunk + 2)
            return 0;
        if (raw[pos + chunk] != '\r' || raw[pos + chunk + 1] != '\n')
            return -1;
        if (out->n + (size_t)chunk > RESPONSE_CAP)
            return -1;
        if (sb_put(out, raw + pos, (size_t)chunk) != 0)
            return -1;
        pos += (size_t)chunk + 2;
    }
    return 0;
}

static int parse_response_headers(const char *hdr, size_t hlen,
                                  int *status_out, long long *clen_out, int *chunked_out)
{
    *status_out = -1;
    *clen_out = -1;
    *chunked_out = 0;
    if (hlen < 12 || memcmp(hdr, "HTTP/", 5) != 0)
        return -1;
    const char *crlf = find_bytes(hdr, hlen, "\r\n", 2);
    size_t llen = crlf ? (size_t)(crlf - hdr) : hlen;
    const char *sp = memchr(hdr, ' ', llen);
    if (!sp)
        return -1;
    while (sp < hdr + llen && *sp == ' ')
        sp++;
    if (sp + 3 > hdr + llen || !isdigit((unsigned char)sp[0]) ||
        !isdigit((unsigned char)sp[1]) || !isdigit((unsigned char)sp[2]))
        return -1;
    if (sp + 3 < hdr + llen && sp[3] != ' ')
        return -1;
    int status = (sp[0] - '0') * 100 + (sp[1] - '0') * 10 + (sp[2] - '0');
    if (status < 200 || status > 299)
        return -1;

    const char *p = crlf ? crlf + 2 : hdr + hlen;
    while (p < hdr + hlen) {
        const char *e = find_bytes(p, hlen - (size_t)(p - hdr), "\r\n", 2);
        if (!e || e == p)
            break;
        size_t line_len = (size_t)(e - p);
        const char *colon = memchr(p, ':', line_len);
        if (colon) {
            size_t name_len = (size_t)(colon - p);
            const char *val = colon + 1;
            while (val < e && (*val == ' ' || *val == '\t'))
                val++;
            if (name_len == 14 && strncasecmp(p, "Content-Length", 14) == 0) {
                unsigned long long v = 0;
                int digits = 0;
                const char *q = val;
                while (q < e) {
                    unsigned char c = (unsigned char)*q;
                    if (c == ' ' || c == '\t') {
                        q++;
                        continue;
                    }
                    if (!isdigit(c))
                        return -1;
                    if (v > (RESPONSE_CAP - (unsigned)(c - '0')) / 10ULL)
                        return -1;
                    v = v * 10ULL + (unsigned)(c - '0');
                    digits++;
                    q++;
                }
                if (digits == 0)
                    return -1;
                *clen_out = (long long)v;
            } else if (name_len == 17 && strncasecmp(p, "Transfer-Encoding", 17) == 0) {
                for (const char *q = val; q + 7 <= e; q++) {
                    if (strncasecmp(q, "chunked", 7) == 0) {
                        *chunked_out = 1;
                        break;
                    }
                }
            }
        }
        p = e + 2;
    }
    *status_out = status;
    return 0;
}

/* One bounded localhost HTTP/1.1 request.  Returns 0 and an allocated body
 * (possibly empty) for a 2xx response; -1 for transport, status, header, body,
 * or deadline failure. */
static int run_http(const char *method, const char *path, const char *body,
                    char **out_body, size_t *out_len, long long deadline)
{
    *out_body = NULL;
    if (out_len)
        *out_len = 0;
    if (!valid_path_chars(path, 1000) || path[0] != '/')
        return -1;
    if (deadline - mono_ms() <= 0)
        return -1;
    char host[256];
    int port = 0;
    if (rsi_host_port(host, sizeof(host), &port) != 0)
        return -1;
    int fd = connect_deadline(host, port, deadline);
    if (fd < 0)
        return -1;

    char hosthdr[300];
    if (host[0] == '[' || !strchr(host, ':')) {
        if (copy_str(hosthdr, sizeof(hosthdr), host) != 0) {
            close(fd);
            return -1;
        }
    } else {
        int hn = snprintf(hosthdr, sizeof(hosthdr), "[%s]", host);
        if (hn < 0 || (size_t)hn >= sizeof(hosthdr)) {
            close(fd);
            return -1;
        }
    }
    struct sbuf req = {0};
    char head[PATH_CAP + 512];
    int hn;
    if (body) {
        hn = snprintf(head, sizeof(head),
                      "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n"
                      "Accept: application/json\r\nContent-Type: application/json\r\n"
                      "Content-Length: %zu\r\n\r\n",
                      method, path, hosthdr, port, strlen(body));
    } else {
        hn = snprintf(head, sizeof(head),
                      "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n"
                      "Accept: application/json\r\n\r\n",
                      method, path, hosthdr, port);
    }
    if (hn < 0 || (size_t)hn >= sizeof(head)) {
        close(fd);
        return -1;
    }
    int rc = -1;
    if (sb_put(&req, head, (size_t)hn) != 0)
        goto done_req;
    if (body && sb_put(&req, body, strlen(body)) != 0)
        goto done_req;
    if (send_all_deadline(fd, req.p, req.n, deadline) != 0)
        goto done_req;

    struct sbuf raw = {0};
    struct sbuf out = {0};
    int header_parsed = 0;
    size_t body_start = 0;
    long long clen = -1;
    int chunked = 0;
    int status = 0;
    int complete = 0;
    for (;;) {
        if (!header_parsed) {
            const char *end = find_bytes(raw.p, raw.n, "\r\n\r\n", 4);
            if (end) {
                size_t hlen = (size_t)(end - raw.p) + 4;
                if (parse_response_headers(raw.p, hlen, &status, &clen, &chunked) != 0)
                    break;
                header_parsed = 1;
                body_start = hlen;
                if (status == 204) {
                    complete = 1;
                    break;
                }
            }
        }
        if (header_parsed) {
            const char *rbody = raw.p ? raw.p + body_start : "";
            size_t rblen = raw.n > body_start ? raw.n - body_start : 0;
            if (chunked) {
                int dr = decode_chunked(rbody, rblen, &out);
                if (dr == 1) {
                    complete = 1;
                    break;
                }
                if (dr < 0)
                    break;
            } else if (clen >= 0) {
                if (rblen >= (size_t)clen) {
                    if (clen > 0 && sb_put(&out, rbody, (size_t)clen) != 0)
                        break;
                    complete = 1;
                    break;
                }
            }
        }
        long long rem = deadline - mono_ms();
        if (rem <= 0)
            break;
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN | POLLERR | POLLHUP;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, (int)(rem > INT_MAX ? INT_MAX : rem));
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pr == 0)
            break;
        char buf[4096];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            if (raw.n + (size_t)n > RESPONSE_CAP + 65536u)
                break;
            if (sb_put(&raw, buf, (size_t)n) != 0)
                break;
            continue;
        }
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            break;
        }
        /* EOF */
        if (!header_parsed)
            break;
        const char *rbody = raw.p ? raw.p + body_start : "";
        size_t rblen = raw.n > body_start ? raw.n - body_start : 0;
        if (chunked) {
            if (decode_chunked(rbody, rblen, &out) == 1)
                complete = 1;
        } else if (clen >= 0) {
            if (rblen >= (size_t)clen && (clen == 0 ||
                sb_put(&out, rbody, (size_t)clen) == 0))
                complete = 1;
        } else {
            if (rblen > 0 && sb_put(&out, rbody, rblen) != 0)
                break;
            complete = 1;
        }
        break;
    }
    if (complete) {
        if (!out.p) {
            out.p = malloc(1);
            if (out.p) {
                out.p[0] = '\0';
                out.n = 0;
            }
        }
        if (out.p) {
            *out_body = out.p;
            if (out_len)
                *out_len = out.n;
            out.p = NULL;
            rc = 0;
        }
    }
    free(out.p);
    free(raw.p);

done_req:
    free(req.p);
    close(fd);
    return rc;
}

static long long request_deadline(long long action_deadline)
{
    long long d = mono_ms() + MOI3_HANDOVER_RSI_TIMEOUT_MS;
    return d < action_deadline ? d : action_deadline;
}

static int rsi_get_json(const char *path, struct jval **out, long long action_deadline)
{
    *out = NULL;
    char *body = NULL;
    size_t len = 0;
    if (run_http("GET", path, NULL, &body, &len, request_deadline(action_deadline)) != 0)
        return -1;
    struct jval *root = jparse(body, len);
    free(body);
    if (!root)
        return -1;
    *out = root;
    return 0;
}

static int rsi_simple(const char *method, const char *path, const char *body,
                      long long action_deadline)
{
    char *resp = NULL;
    size_t len = 0;
    int r = run_http(method, path, body, &resp, &len,
                     request_deadline(action_deadline));
    free(resp);
    return r;
}

/* ------------------------------------------------------------------------- */
/* surface / display / streamParameters validation                           */
/* ------------------------------------------------------------------------- */

/* A matching slot must not overrule a conflicting display, and one good
 * field must not mask another resource's id or URI. A foreign surface only
 * needs one claim on the native display to veto a mutation. */
static int reference(const struct jval *ref, const char *name, const char *uri, int any)
{
    if (!ref) return 0;
    const char *id = strrchr(uri, '/') + 1; /* validated collection URI */
    if (ref->type == J_STR)
        return !strcmp(ref->s, uri) || !strcmp(ref->s, id) || !strcmp(ref->s, name);
    if (ref->type != J_OBJ) return 0;
    const char *keys[] = {"id", "name", "uri"};
    const char *values[] = {id, name, uri};
    int matched = 0;
    for (int i = 0; i < 3; ++i) {
        const struct jval *v = jget(ref, keys[i]);
        if (!v) continue;
        if (v->type == J_STR && !strcmp(v->s, values[i])) {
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

static int resource_uri(const char *collection, const char *name, char *uri, long long deadline)
{
    char path[96];
    snprintf(path, sizeof(path), "/displaymanagement/%s", collection);
    struct jval *root = NULL;
    if (rsi_get_json(path, &root, deadline)) return -1;
    const struct jval *el = NULL;
    int rc = -1;
    if (!find_unique_named(response_list(root, collection), name, 0, &el)) {
        const char *u = jstr_field(el, "uri");
        const char *id = jstr_field(el, "id");
        if (valid_uri(u, collection) && (!jget(el, "id") || (id && !strcmp(id, strrchr(u, '/') + 1))))
            rc = copy_str(uri, URI_CAP, u);
    }
    jval_free(root);
    return rc;
}

/* Missing/empty streamParameters is a parked surface. Any other value must
 * identify the actual native stream, including on idempotent crash recovery. */
static int native_surface(struct route *r, const struct jval *el)
{
    const char *uri = jstr_field(el, "uri");
    const char *id = jstr_field(el, "id");
    if (!valid_uri(uri, "renderingSurfaces") || (jget(el, "id") && (!id || strcmp(id, strrchr(uri, '/') + 1))) ||
        !reference(jget(el, "display"), NAV_DISPLAY_NAME, r->display, 0) ||
        (jget(el, "internalIdentifier") && !j_identifier_is(jget(el, "internalIdentifier"), 33)) ||
        (jget(el, "width") && !j_identifier_is(jget(el, "width"), 1280)) ||
        (jget(el, "height") && !j_identifier_is(jget(el, "height"), 480))) return -1;
    if (r->surface[0] && strcmp(r->surface, uri)) return -1;
    if (copy_str(r->surface, sizeof(r->surface), uri)) return -1;
    const struct jval *sp = jget(el, "streamParameters");
    r->linked = sp && sp->type != J_NULL && !(sp->type == J_STR && !*sp->s) &&
                !((sp->type == J_OBJ || sp->type == J_ARR) && !sp->n);
    return r->linked && !reference(sp, NAV_STREAM_NAME, r->stream, 0) ? -1 : 0;
}

static int route_read(struct route *r, long long deadline)
{
    struct jval *root = NULL;
    memset(r, 0, sizeof(*r));
    if (resource_uri("displays", NAV_DISPLAY_NAME, r->display, deadline) ||
        resource_uri("streamParameters", NAV_STREAM_NAME, r->stream, deadline) ||
        rsi_get_json("/displaymanagement/renderingSurfaces", &root, deadline)) return -1;
    const struct jval *list = response_list(root, "renderingSurfaces");
    int rc = -1;
    if (!list) goto done;
    for (size_t i = 0; i < list->n; ++i) {
        const struct jval *el = list->items[i];
        if (!el || el->type != J_OBJ) goto done;
        if (element_name_equals(el, NAV_SURFACE_NAME)) {
            if (r->surface[0] || native_surface(r, el)) goto done;
        } else if (j_identifier_is(jget(el, "internalIdentifier"), 33) ||
                   reference(jget(el, "display"), NAV_DISPLAY_NAME, r->display, 1)) goto done;
    }
    rc = 0;
done:
    jval_free(root);
    return rc;
}

static int readback(struct route *r, long long deadline)
{
    struct jval *root = NULL;
    if (rsi_get_json(r->surface, &root, deadline)) return -1;
    const struct jval *el = NULL;
    int rc = response_unique_named(root, NAV_SURFACE_NAME, &el);
    if (!rc) rc = native_surface(r, el);
    jval_free(root);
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
    struct jval *root = NULL;
    if (rsi_get_json("/displaymanagement/streamParameters", &root, deadline) == 0) {
        const struct jval *list = response_list(root, "streamParameters");
        const struct jval *sp = NULL;
        if (list && find_unique_named(list, NAV_STREAM_NAME, 1, &sp) == 0) {
            const char *v = jstr_field(sp, "ipAddress");
            if (!v || !v[0])
                v = jstr_field(sp, "ip");
            if (valid_endpoint_ip(v))
                (void)copy_str(ip, sizeof(ip), v);
            int p = 0;
            if (jval_port(jget(sp, "port"), &p))
                port = p;
        }
    }
    jval_free(root);

    char iface[64];
    if (detect_cluster_iface(iface, sizeof(iface)) != 0)
        (void)copy_str(iface, sizeof(iface), DEFAULT_IFACE);

    char dst[96];
    if (ip[0]) {
        if (strchr(ip, '%')) {
            if (copy_str(dst, sizeof(dst), ip) != 0)
                (void)copy_str(dst, sizeof(dst), DEFAULT_GROUP_DST);
        } else {
            int n = snprintf(dst, sizeof(dst), "%s%%%s", ip, iface);
            if (n < 0 || (size_t)n >= sizeof(dst))
                (void)copy_str(dst, sizeof(dst), DEFAULT_GROUP_DST);
        }
    } else {
        if (copy_str(dst, sizeof(dst), DEFAULT_GROUP_DST) != 0)
            return -1;
    }
    if (!strchr(dst, '%')) {
        char with_iface[96];
        int n = snprintf(with_iface, sizeof(with_iface), "%s%%%s", dst, iface);
        if (n < 0 || (size_t)n >= sizeof(with_iface))
            return -1;
        if (copy_str(dst, sizeof(dst), with_iface) != 0)
            return -1;
    }
    if (copy_str(out->dst, sizeof(out->dst), dst) != 0)
        return -1;
    out->port = port ? port : DEFAULT_GROUP_PORT;
    return 0;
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

/* MS-S reports encoder creation on its HTTP log, not in RSI. Use a short
 * subscription per operation, never a persistent process or on-disk log. */
static ssize_t log_read(int fd, char *buf, size_t size, long long deadline)
{
    for (;;) {
        long long left = deadline - mono_ms();
        if (left <= 0) return 0;
        struct pollfd pfd = {fd, POLLIN, 0};
        int rc = poll(&pfd, 1, (int)left);
        if (!rc) return 0;
        if (rc > 0) {
            ssize_t n = recv(fd, buf, size, 0);
            if (n >= 0) return n ? n : -1;
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
        }
        if (errno != EINTR) return -1;
    }
}

static int log_mark(int fd, long long deadline)
{
    char buf[4096];
    while (mono_ms() < deadline) {
        ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        if (!n || (n < 0 && errno != EINTR)) break;
    }
    return -1;
}

static int log_open(long long deadline)
{
    char host[256], header[4096];
    int port;
    if (rsi_host_port(host, sizeof(host), &port)) return -1;
    const char *p = env_nonempty("MOI3_HANDOVER_LOG_PORT");
    long logport = p ? strtol(p, NULL, 10) : 54321;
    if ((p && !all_digits(p)) || logport < 1 || logport > 65535) return -1;
    int fd = connect_deadline(host, (int)logport, deadline);
    if (fd < 0) return -1;
    /* HTTP/1.0 requests a plain, unchunked event stream. Discard headers
     * and anything already buffered (including replayed share events). */
    static const char req[] = "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n";
    if (!send_all_deadline(fd, req, sizeof(req) - 1, deadline)) {
        size_t used = 0;
        while (used < sizeof(header) - 1) {
            ssize_t n = log_read(fd, header + used, sizeof(header) - used - 1, deadline);
            if (n <= 0) break;
            used += (size_t)n;
            header[used] = 0;
            if (!strstr(header, "\r\n\r\n")) continue;
            int status;
            if (sscanf(header, "HTTP/%*d.%*d %d", &status) == 1 && status == 200 &&
                !log_mark(fd, deadline)) return fd;
            break;
        }
    }
    close(fd);
    return -1;
}

static int wait_share(int fd, long long deadline)
{
    /* Match across recv boundaries. startShare, unshare and slot 330 are
     * not proof of an encoder for slot 33. */
    static const char key[] = "share_surface_id = " NAV_SURFACE_SLOT;
    char buf[4096];
    size_t matched = 0;
    int boundary = 1;
    for (;;) {
        ssize_t n = log_read(fd, buf, sizeof(buf), deadline);
        if (n <= 0) return (int)n;
        for (ssize_t i = 0; i < n; ++i) {
            unsigned char c = (unsigned char)buf[i];
            int end = !isalnum(c) && c != '_';
            if (!key[matched] && end) return 1;
            if ((matched || boundary) && key[matched] && c == key[matched]) ++matched;
            else matched = 0;
            boundary = end;
        }
    }
}

int cluster_park(int port, int (*journal)(int))
{
    long long deadline = mono_ms() + MOI3_HANDOVER_PARK_DEADLINE_MS;
    /* Don't borrow the native port if handback can't be observed. */
    int fd = log_open(request_deadline(deadline));
    if (fd < 0) return -1;
    close(fd);
    struct route route;
    if (route_read(&route, deadline) || journal(port)) return -1;
    return park_native(&route, deadline);
}

#ifndef MOI3_SHARE_WAIT_MS
#define MOI3_SHARE_WAIT_MS 3000
#endif

static int resync(const struct route *r, int fd, long long deadline)
{
    if (!unchanged(r, deadline) || deadline - mono_ms() < 2 * MOI3_HANDOVER_RSI_TIMEOUT_MS + 1100)
        return -1;
    /* A timed-out POST may have taken effect. Always send the rising edge,
     * in a different realtime second (MS-S latches at one-second resolution). */
    (void)rsi_simple("POST", r->stream, "{\"resync\":false}", deadline);
    time_t second = time(NULL);
    long long limit = mono_ms() + 1050;
    while (time(NULL) == second && mono_ms() < limit) poll(NULL, 0, 10);
    int marked = !log_mark(fd, request_deadline(deadline - MOI3_HANDOVER_RSI_TIMEOUT_MS));
    (void)rsi_simple("POST", r->stream, "{\"resync\":true}", deadline);
    return marked && wait_share(fd, deadline) == 1 ? 0 : -1;
}

int cluster_restore(void)
{
    long long deadline = mono_ms() + MOI3_HANDOVER_RESTORE_DEADLINE_MS;
    int fd = log_open(request_deadline(deadline));
    struct route route;
    int rc = -1;
    if (route_read(&route, deadline)) goto done;
    int observed = fd >= 0 && !log_mark(fd, request_deadline(deadline));
    int already_linked = route.linked;
    /* Repair even if the log went away mid-session, but keep the journal
     * until we can prove the encoder is actually running. */
    if (link_native(&route, deadline) || !observed) goto done;
    long long fast = mono_ms() + MOI3_SHARE_WAIT_MS;
    int shared = already_linked ? 0 : wait_share(fd, fast < deadline ? fast : deadline);
    if (shared < 0 || (!shared && resync(&route, fd, deadline))) goto done;
    if (unchanged(&route, deadline)) rc = 0;
done:
    if (fd >= 0) close(fd);
    return rc;
}
