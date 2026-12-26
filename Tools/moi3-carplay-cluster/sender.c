/*
 * Remultiplex Annex B H.264 access units into MPEG-TS and transmit them over
 * RTP/IPv6 multicast without decoding or re-encoding the video.
 *
 * Factory cluster transport:
 *   RTP payload type 33 (RFC 2250), six 188-byte TS packets per datagram
 *   SSRC 100000, RTP timestamp in milliseconds, PES timestamps at 90 kHz
 *   PAT PID 0, transport stream ID 100, program 1, PMT PID 1000
 *   H.264 stream type 0x1B, video and PCR on PID 17
 *
 * In monitor mode the AF_UNIX input stays connected independently of UDP
 * ownership. The supervisor supplies the native source port and optional
 * sequence and clock sample at bind time. Resume transmission only at a
 * decodable IDR with matching parameter sets. Pace frames and individual
 * datagrams separately to absorb bursts without interleaving access units.
 */

#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE             /* SO_BINDTODEVICE, ppoll, usleep under -std=c11 */
#endif

#if defined(MIB3_UNIT_AARCH64)
/* ---- freestanding build against the unit's glibc: no host headers ---- */
typedef unsigned long     usize_t;
typedef unsigned long long u64;
typedef unsigned int      u32;
typedef unsigned short    u16;
typedef unsigned char     u8;

typedef struct { u16 family; u16 port; u32 flow; u8 addr[16]; u32 scope; } in6_t;
typedef struct { u16 family; char path[108]; } un_t;
typedef struct { long sec; long nsec; } tspec_t;

extern int   open(const char *, int, ...);
extern long  read(int, void *, usize_t);
extern long  write(int, const void *, usize_t);
extern long  send(int, const void *, usize_t, int);
#define MSG_DONTWAIT 0x40
#define MSG_NOSIGNAL 0x4000
extern int   close(int);
extern int   unlink(const char *);
extern int   rename(const char *, const char *);
extern int   chmod(const char *, unsigned);
extern int   ioctl(int, unsigned long, ...);
extern int   socket(int, int, int);
extern int   setsockopt(int, int, int, const void *, unsigned);
extern int   bind(int, const void *, unsigned);
extern int   connect(int, const void *, unsigned);
extern int   listen(int, int);
extern int   accept(int, void *, unsigned *);
extern void *malloc(usize_t);
extern void *realloc(void *, usize_t);
extern void  free(void *);
extern void *memset(void *, int, usize_t);
extern void *memcpy(void *, const void *, usize_t);
extern int   memcmp(const void *, const void *, usize_t);
extern int   strcmp(const char *, const char *);
extern int   strncmp(const char *, const char *, usize_t);
extern usize_t strlen(const char *);
extern int   atoi(const char *);
extern int   inet_pton(int, const char *, void *);
extern unsigned if_nametoindex(const char *);
extern int   clock_gettime(int, void *);
extern int   poll(void *, unsigned long, int);
/* Use ppoll for sub-millisecond datagram deadlines. */
extern int   ppoll(void *, unsigned long, const void *, const void *);
extern int   usleep(unsigned);
extern u16   htons(u16);
extern void  _exit(int);

#define AF_UNIX_         1
#define AF_INET6_        10
#define SOCK_STREAM_     1
#define SOCK_DGRAM_      2
#define SOL_SOCKET_      1
#define SO_BINDTODEVICE_ 25
#define SO_PRIORITY_     12
#define IPPROTO_IPV6_    41
#define IPV6_MULTICAST_IF_   17
#define IPV6_MULTICAST_HOPS_ 18
#define IPV6_MULTICAST_LOOP_ 19
#define IPV6_JOIN_GROUP_     20
#define SO_REUSEADDR_        2
#define SO_REUSEPORT_        15
#define CLOCK_MONOTONIC_ 1
#define O_RDONLY_        0
#define O_WRONLY_        1
#define O_CREAT_         0x40
#define O_TRUNC_         0x200
#define STDERR_          2
#define FIONREAD_        0x541B   /* asm-generic (aarch64) */
/* our own struct field names (see in6_t/un_t/tspec_t above) */
#define FAMILY_   family
#define PORT_     port
#define ADDR_     addr
#define UFAMILY_  family
#define UPATH_    path
#define SEC_      sec
#define NSEC_     nsec
#define SLEN_SET6(s) ((void)0)
#define SLEN_SETU(s) ((void)0)
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <poll.h>
typedef unsigned long usize_t;
typedef uint64_t u64; typedef uint32_t u32; typedef uint16_t u16; typedef uint8_t u8;
typedef struct sockaddr_in6 in6_t;
typedef struct sockaddr_un  un_t;
typedef struct timespec     tspec_t;
#define FAMILY_   sin6_family
#define PORT_     sin6_port
#define ADDR_     sin6_addr
#define PATH_     sun_path
#define UFAMILY_  sun_family
#define UPATH_    sun_path
#define SEC_      tv_sec
#define NSEC_     tv_nsec
#if defined(__APPLE__)
#define SLEN_SET6(s) ((s).sin6_len = sizeof(s))
#define SLEN_SETU(s) ((s).sun_len = sizeof(s))
#else
#define SLEN_SET6(s) ((void)0)
#define SLEN_SETU(s) ((void)0)
#endif
#define AF_UNIX_  AF_UNIX
#define AF_INET6_ AF_INET6
#define SOCK_STREAM_ SOCK_STREAM
#define SOCK_DGRAM_  SOCK_DGRAM
#define SOL_SOCKET_  SOL_SOCKET
#if defined(__linux__)
#define SO_BINDTODEVICE_ SO_BINDTODEVICE
#define SO_PRIORITY_     SO_PRIORITY
#endif
#define IPPROTO_IPV6_    IPPROTO_IPV6
#define IPV6_MULTICAST_IF_   IPV6_MULTICAST_IF
#define IPV6_MULTICAST_HOPS_ IPV6_MULTICAST_HOPS
#define IPV6_MULTICAST_LOOP_ IPV6_MULTICAST_LOOP
#define IPV6_JOIN_GROUP_     IPV6_JOIN_GROUP
#define SO_REUSEADDR_        SO_REUSEADDR
#define SO_REUSEPORT_        SO_REUSEPORT
#define CLOCK_MONOTONIC_ CLOCK_MONOTONIC
#define O_RDONLY_ O_RDONLY
#define O_WRONLY_ O_WRONLY
#define O_CREAT_  O_CREAT
#define O_TRUNC_  O_TRUNC
#define STDERR_   2
#define FIONREAD_ FIONREAD
#endif

/* ---- tiny logger (works in both builds; no printf dependency) ---- */
static void write_raw(int fd, const void *p, usize_t n)
{
    long r = write(fd, p, n);
    (void)r;
}
static void say(const char *s) { usize_t n = strlen(s); write_raw(STDERR_, s, n); }
static void say_int(const char *tag, long v)
{
    char b[96]; int k = 0;
    while (*tag) b[k++] = *tag++;
    if (v < 0) { b[k++] = '-'; v = -v; }
    char t[24]; int j = 0;
    if (!v) t[j++] = '0';
    while (v) { t[j++] = (char)('0' + v % 10); v /= 10; }
    while (j--) b[k++] = t[j];
    b[k++] = '\n';
    write_raw(STDERR_, b, k);
}

/* Append a number without the newline emitted by say_int(). */
static void say_num(long v)
{
    char b[24]; int k = 0, j;
    int neg = 0;
    if (v < 0) { neg = 1; v = -v; }
    do { b[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    if (neg) b[k++] = '-';
    for (j = 0; j < k / 2; j++) { char c = b[j]; b[j] = b[k-1-j]; b[k-1-j] = c; }
    write_raw(STDERR_, b, k);
}

/* ------------------------------------------------------------------ defaults */
#define DEF_IFACE      "eth0.3"
#define DEF_DST        "ff14::2:4%" DEF_IFACE
#define DEF_PORT       42800
#define DEF_SSRC       100000u
#define DEF_TSID       100
#define DEF_PMT_PID    1000
#define DEF_ES_PID     17
#define DEF_PCR_PID    17
#define DEF_NDGRAM     6
#define DEF_CONN_STATE "/dev/shm/pathb_conn.state"
#define DEF_CTL        "/dev/shm/pathb_sender.ctl"

/* The supervisor reads an atomic snapshot from --conn-state. An open socket can
 * outlive wireless video, so input progress is tracked separately. */
static char g_conn_path[112];

/* conn reports the receiver connection; bound identifies the local UDP port.
 * ready requires a complete IDR write on the current connection and binding.
 * au counts incoming access units, including those seen before binding. out
 * counts units with all local writes complete. ms and seq distinguish fresh
 * publications from stale state. */
static u64 g_au_in, g_au_out;
static int g_conn, g_ready, g_bound;
static u64 g_state_last_ms;
static unsigned long g_state_seq;

static u64 now_ms(void);                       /* defined further down */

#define PUB_INT(v) do { unsigned long long v_ = (unsigned long long)(v); \
                        char t_[24]; int j_ = 0;                             \
                        if (!v_) t_[j_++] = '0';                             \
                        while (v_) { t_[j_++] = (char)('0' + (int)(v_ % 10)); v_ /= 10; } \
                        while (j_--) b[k_++] = t_[j_]; } while (0)
#define PUB_STR(s) do { const char *q_ = (s); while (*q_) b[k_++] = *q_++; } while (0)

static void state_publish(void)
{
    if (!g_conn_path[0]) return;
    char b[160]; int k_ = 0;
    PUB_STR("conn=");  PUB_INT(g_conn);
    PUB_STR(" ready="); PUB_INT(g_ready);
    PUB_STR(" bound="); PUB_INT(g_bound);
    PUB_STR(" au=");    PUB_INT(g_au_in);
    PUB_STR(" out=");   PUB_INT(g_au_out);
    PUB_STR(" ms=");    PUB_INT(now_ms());
    g_state_seq++;
    PUB_STR(" seq=");   PUB_INT(g_state_seq);
    b[k_++] = '\n';
    /* Rename a complete snapshot over the previous one. A partial state line
     * could otherwise be interpreted as a disconnect. */
    { char tp[128]; int j = 0;
      while (g_conn_path[j] && j < (int)sizeof tp - 5) { tp[j] = g_conn_path[j]; j++; }
      { const char *sfx = ".tmp"; int m = 0; while (sfx[m]) { tp[j + m] = sfx[m]; m++; } tp[j + m] = 0; }
      int fd = open(tp, O_WRONLY_ | O_CREAT_ | O_TRUNC_, 0644);
      if (fd >= 0) {
          long wr = write(fd, b, (usize_t)k_);
          close(fd);
          if (wr == (long)k_) rename(tp, g_conn_path);
          else unlink(tp);
      } }
    g_state_last_ms = now_ms();
}

/* Transitions publish immediately; steady state publishes on a 200 ms clock.
 * Called from the loops, never from the packet path. */
static void state_maybe(int force)
{
    if (!force && now_ms() - g_state_last_ms < 200) return;
    state_publish();
}

static void conn_state(int c)
{
    g_conn = c ? 1 : 0;
    if (!c) g_ready = 0;
    state_publish();
}

#include "carplay.h"

#define TS_LEN   188
#define RTP_LEN  12
#define MAX_PKTS 32
#define DGRAM_CAP (RTP_LEN + MAX_PKTS * TS_LEN)

/* ---------------------------------------------------------------- ts writer */
static u32 crc32_mpeg(const u8 *p, usize_t n)
{
    u32 crc = 0xFFFFFFFFu;
    for (usize_t i = 0; i < n; i++) {
        crc ^= (u32)p[i] << 24;
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x80000000u) ? ((crc << 1) ^ 0x04C11DB7u) : (crc << 1);
    }
    return crc;
}

/* Match the factory adaptation field: set random_access_indicator on the first
 * packet of every access unit, not only IDRs. Signal PCR separately so frames
 * between clock samples still mark their presentation boundary. */
#define AF_RAI 0x40
#define AF_PCR 0x10

static void pack_ts(u8 *o, int pid, int pusi, int cc,
                    const u8 *pay, int plen, int want_pcr, u64 pcr_90k, int rai)
{
    memset(o, 0xFF, TS_LEN);
    o[0] = 0x47;
    o[1] = (u8)((pusi ? 0x40 : 0x00) | ((pid >> 8) & 0x1F));
    o[2] = (u8)(pid & 0xFF);

    /* Stuff before the payload, including on short PES starts with RAI/PCR.
     * A 183-byte payload leaves just the adaptation_field_length byte (0). */
    int adaptation = TS_LEN - 4 - plen;
    if (!adaptation) {
        o[3] = (u8)(0x10 | (cc & 0x0F));
        if (pay && plen) memcpy(o + 4, pay, plen);
    } else {
        int off = 4 + adaptation;
        o[3] = (u8)(0x30 | (cc & 0x0F));
        o[4] = (u8)(adaptation - 1);
        if (want_pcr) {
            u64 base = pcr_90k & 0x1FFFFFFFFull; u32 ext = 0;
            o[5]  = (u8)((rai ? AF_RAI : 0) | AF_PCR);
            o[6]  = (u8)(base >> 25);
            o[7]  = (u8)(base >> 17);
            o[8]  = (u8)(base >> 9);
            o[9]  = (u8)(base >> 1);
            o[10] = (u8)(((base & 1) << 7) | 0x7E | (ext >> 8));
            o[11] = (u8)(ext & 0xFF);
        } else if (adaptation > 1) {
            o[5] = rai ? AF_RAI : 0;
        }
        if (pay && plen) memcpy(o + off, pay, plen);
    }
}

static void pack_pat(u8 *o, int tsid, int pmt_pid, int cc)
{
    u8 sec[16]; int n = 0;
    sec[n++] = 0x00;
    sec[n++] = 0xB0; sec[n++] = 0x0D;
    sec[n++] = (u8)(tsid >> 8); sec[n++] = (u8)tsid;
    sec[n++] = 0xDB;
    sec[n++] = 0x00; sec[n++] = 0x00;
    sec[n++] = 0x00; sec[n++] = 0x01;
    sec[n++] = (u8)(0xE0 | ((pmt_pid >> 8) & 0x1F));
    sec[n++] = (u8)(pmt_pid & 0xFF);
    u32 c = crc32_mpeg(sec, (usize_t)n);
    sec[n++] = (u8)(c >> 24); sec[n++] = (u8)(c >> 16);
    sec[n++] = (u8)(c >> 8);  sec[n++] = (u8)c;

    u8 pay[184];
    memset(pay, 0xFF, sizeof pay);
    pay[0] = 0x00;                     /* pointer_field */
    memcpy(pay + 1, sec, (usize_t)n);
    pack_ts(o, 0, 1, cc, pay, 184, 0, 0, 0);
}

static void pack_pmt(u8 *o, int pmt_pid, int pcr_pid, int es_pid, int cc)
{
    u8 sec[32]; int n = 0;
    sec[n++] = 0x02;
    sec[n++] = 0xB0; sec[n++] = 0x12;
    sec[n++] = 0x00; sec[n++] = 0x01;
    sec[n++] = 0xC3;
    sec[n++] = 0x00; sec[n++] = 0x00;
    sec[n++] = (u8)(0xE0 | ((pcr_pid >> 8) & 0x1F));
    sec[n++] = (u8)(pcr_pid & 0xFF);
    sec[n++] = 0xF0; sec[n++] = 0x00;
    sec[n++] = 0x1B;                   /* H.264 */
    sec[n++] = (u8)(0xE0 | ((es_pid >> 8) & 0x1F));
    sec[n++] = (u8)(es_pid & 0xFF);
    sec[n++] = 0xF0; sec[n++] = 0x00;
    u32 c = crc32_mpeg(sec, (usize_t)n);
    sec[n++] = (u8)(c >> 24); sec[n++] = (u8)(c >> 16);
    sec[n++] = (u8)(c >> 8);  sec[n++] = (u8)c;

    u8 pay[184];
    memset(pay, 0xFF, sizeof pay);
    pay[0] = 0x00;
    memcpy(pay + 1, sec, (usize_t)n);
    pack_ts(o, pmt_pid, 1, cc, pay, 184, 0, 0, 0);
}

static int pes_header(u8 *o, u64 pts)
{
    o[0] = 0x00; o[1] = 0x00; o[2] = 0x01; o[3] = 0xE0;
    o[4] = 0x00; o[5] = 0x00;
    o[6] = 0x80; o[7] = 0x80; o[8] = 0x05;
    o[9]  = (u8)(0x21 | (((pts >> 30) & 0x07) << 1));
    o[10] = (u8)((pts >> 22) & 0xFF);
    o[11] = (u8)(((pts >> 14) & 0xFE) | 0x01);
    o[12] = (u8)((pts >> 7) & 0xFF);
    o[13] = (u8)(((pts << 1) & 0xFE) | 0x01);
    return 14;
}

/* ------------------------------------------------------------------ muxer */
/* Reverse hint to the receiver: a single coalesced keyframe request ('K').
 * The peer may disconnect concurrently, so never block or raise SIGPIPE. */
typedef struct {
    int fd;
    int pending;
} Feedback;

static void feedback_send(Feedback *f)
{
    if (!f->pending) return;
    u8 request = MIB3_HELP_KEYFRAME;
    long n = send(f->fd, &request, 1, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n > 0) f->pending = 0;
    /* EAGAIN leaves it queued for POLLOUT; a dead peer wakes HUP/ERR and
     * breaks the connection loop. */
}

static void request_keyframe(Feedback *f)
{
    f->pending = 1;
    feedback_send(f);
}

typedef struct {
    u8       dg[DGRAM_CAP];
    int      ndg, npk;
    int      cc_pat, cc_pmt, cc_es;
    u16      seq;
    u64      t0_ms, base_ticks, last_psi_ms, pts_last, last_pcr_ms;
    int      out_fd;
    u32      ssrc;
    int      tsid, pmt_pid, es_pid, pcr_pid;
    u64      wfail;              /* datagram writes that did not complete */
    int      au_failed, au_opens_gate;
    Feedback feedback;

    /* Mux a complete access unit before scheduling its datagrams. Track
     * cumulative payload offsets so PSI, adaptation fields and padding do not
     * distort the pacing interval. */
    u8      *dbuf;               /* AU datagrams, `drow` bytes each              */
    u32     *dlen;               /* bytes in datagram i                          */
    u32     *dcum;               /* cumulative AU payload bytes through dgram i  */
    int      dcap, dndg, dcursor, drow;
    u64      au_t0_ns;           /* CLOCK_MONOTONIC ns when this AU started      */
    u64      au_iv_ms;           /* slot to spread it over (0 = unspaced)        */
    u64      au_payload;         /* announced AU payload size (the budget)       */
    u64      au_done;            /* payload bytes handed to the muxer so far     */
    int      overrun_seen;       /* counted the collapse for this AU already     */
    u64      spread_overruns;    /* spreads that ran past their slot             */
    u64      spread_skipped;     /* AUs emitted UNSPACED on purpose (--no-jit)   */
    u64      deferred_arms;      /* release ticks that waited for a frame to finish */
    u64      pace_oom;           /* AUs that fell back to immediate (no buffer)  */
} Mux;

static u64 now_ms(void)
{
    tspec_t ts; clock_gettime(CLOCK_MONOTONIC_, &ts);
    return (u64)ts.SEC_ * 1000u + (u64)ts.NSEC_ / 1000000u;
}

/* Sub-millisecond datagram deadlines use the same monotonic clock as the frame
 * scheduler. */
static u64 now_ns(void)
{
    tspec_t ts; clock_gettime(CLOCK_MONOTONIC_, &ts);
    return (u64)ts.SEC_ * 1000000000ull + (u64)ts.NSEC_;
}

/* Both paced and immediate output pass through this write site. */
static void mux_dg_write(Mux *m, u8 *p, int total)
{
    /* A short or failed datagram write invalidates the entire access unit for
     * readiness and output accounting. */
    /* MU1940 samples monotonic milliseconds per send, including paced fragments.
     * Queued datagrams discarded on disconnect consume no RTP sequence numbers. */
    u32 t = (u32)now_ms();
    p[2] = (u8)(m->seq >> 8); p[3] = (u8)m->seq++;
    p[4] = (u8)(t >> 24); p[5] = (u8)(t >> 16);
    p[6] = (u8)(t >> 8);  p[7] = (u8)t;
    long w = write(m->out_fd, p, (usize_t)total);
    if (w != (long)total) {
        m->wfail++;
        m->au_failed = 1;
        if (m->wfail <= 3 || (m->wfail & 0xff) == 0) {
            say("mux: WRITE FAILED (datagram lost) count=");
            say_int("", (long)m->wfail);
        }
    }
}

/* Make room for one more buffered datagram.  The three arrays are grown
 * independently and the committed state is only advanced when the LAST of them
 * succeeds, so a partial failure can never leave dcap ahead of a short array. */
static int mux_dg_reserve(Mux *m)
{
    if (m->dndg < m->dcap) return 1;
    int ncap = m->dcap ? m->dcap * 2 : 64;
    if (ncap > 2048) return 0;
    { u8  *nb = (u8 *)realloc(m->dbuf, (usize_t)ncap * (usize_t)m->drow);
      if (!nb) return 0;
      m->dbuf = nb; }
    { u32 *nl = (u32 *)realloc(m->dlen, (usize_t)ncap * sizeof(u32));
      if (!nl) return 0;
      m->dlen = nl; }
    { u32 *nc = (u32 *)realloc(m->dcum, (usize_t)ncap * sizeof(u32));
      if (!nc) return 0;
      m->dcum = nc; }
    m->dcap = ncap;
    return 1;
}

/* Record the payload offset at each datagram boundary. Packet counts alone
 * cannot predict the overhead of PSI, PCR and stuffing. */
static void mux_dg_buffer(Mux *m, int total)
{
    if (!mux_dg_reserve(m)) {
        /* On allocation failure, bypass pacing for the rest of this access unit
         * and count the fallback. */
        mux_dg_write(m, m->dg, total);
        m->au_iv_ms = 0;
        m->pace_oom++;
        return;
    }
    memcpy(m->dbuf + (usize_t)m->dndg * (usize_t)m->drow, m->dg, (usize_t)total);
    m->dlen[m->dndg] = (u32)total;
    m->dcum[m->dndg] = (u32)(m->au_done > 0xFFFFFFFFull ? 0xFFFFFFFFull : m->au_done);
    m->dndg++;
}

static void mux_flush(Mux *m)
{
    if (m->ndg == 0) return;
    int total = RTP_LEN + m->ndg * TS_LEN;
    m->dg[0] = 0x80;
    m->dg[1] = 0x21;                                    /* PT 33 = MPEG-TS */
    m->dg[8]  = (u8)(m->ssrc >> 24); m->dg[9]  = (u8)(m->ssrc >> 16);
    m->dg[10] = (u8)(m->ssrc >> 8);  m->dg[11] = (u8)m->ssrc;
    /* A zero pacing interval selects direct output. */
    if (m->au_iv_ms) mux_dg_buffer(m, total);
    else             mux_dg_write(m, m->dg, total);
    m->ndg = 0;
}

static void mux_push(Mux *m, const u8 *pkt)
{
    memcpy(m->dg + RTP_LEN + m->ndg * TS_LEN, pkt, TS_LEN);
    if (++m->ndg >= m->npk) mux_flush(m);
}

/* Schedule datagrams by payload position so large IDRs do not overflow the
 * cluster receive buffer. The main loop waits in ppoll rather than sleeping
 * inside the write path, keeping input and control handling responsive. */

/* Use the midpoint of each datagram's payload range. For N equal payloads,
 * deadline(i) = start + interval * (i + 0.5) / N. This centers a single
 * datagram in its slot and leaves room before the next access unit. */
static u64 emit_due_ns(const Mux *m, int i)
{
    u64 total = m->au_payload ? m->au_payload : 1;
    u64 lo = (i > 0) ? m->dcum[i - 1] : 0;
    u64 hi = m->dcum[i];
    u64 mid;
    if (hi > total) hi = total;
    if (lo > hi) lo = hi;
    mid = lo + (hi - lo) / 2;
    return m->au_t0_ns + (m->au_iv_ms * 1000000ull * mid) / total;
}

/* Called once per live AU, after the final write, never on cancellation.
 * Successful writes mean local acceptance, not delivery to the cluster. */
static void emit_complete(Mux *m)
{
    m->dndg = m->dcursor = 0;
    m->au_iv_ms = 0;
    m->overrun_seen = 0;
    if (m->au_failed) return;
    g_au_out++;
    if (m->au_opens_gate && g_conn) {
        g_ready = 1;
        state_maybe(1);
    }
}

/* Publish every datagram of the in-flight AU whose deadline has passed.
 * NEVER blocks: writes at most EMIT_BURST datagrams (~9 KB, ~70 us) per call, so
 * the reader is never held off.  Returns 1 while datagrams remain. */
#define EMIT_BURST 8
static int emit_pump(Mux *m, u64 now)
{
    int n = 0;
    if (m->dcursor >= m->dndg) {
        m->dndg = m->dcursor = 0;
        m->au_iv_ms = 0;
        return 0;                            /* nothing in flight */
    }
    /* DUE FIRST.  A datagram whose deadline has arrived is normal traffic even if
     * that deadline is the last microsecond of the slot -- checking the slot
     * BEFORE the deadline is what turned every frame's tail into a "collapse". */
    while (m->dcursor < m->dndg && n < EMIT_BURST) {
        if (now < emit_due_ns(m, m->dcursor)) break;
        mux_dg_write(m, m->dbuf + (usize_t)m->dcursor * (usize_t)m->drow,
                     (int)m->dlen[m->dcursor]);
        m->dcursor++; n++;
    }
    /* If the slot expires with data pending, extend it at the original byte
     * rate. Sending the entire remainder immediately would concentrate the
     * largest burst at the end of a late frame. */
    if (m->dcursor < m->dndg && m->au_iv_ms &&
        now > m->au_t0_ns + m->au_iv_ms * 1000000ull) {
        if (!m->overrun_seen) { m->spread_overruns++; m->overrun_seen = 1; }
        { u64 total = m->au_payload ? m->au_payload : 1;
          u64 done  = (m->dcursor > 0) ? m->dcum[m->dcursor - 1] : 0;
          u64 rem   = (done < total) ? (total - done) : 0;
          u64 extra = (rem * m->au_iv_ms) / total;
          if (!extra) extra = 1;
          m->au_t0_ns = now;              /* re-anchor: same rate, more time */
          m->au_iv_ms = extra;
        }
    }
    if (m->dcursor >= m->dndg) {
        emit_complete(m);
        return 0;
    }
    return 1;
}

/* Drain pending datagrams before reusing the buffer. Access units must never
 * interleave on the wire. */
static void emit_drain(Mux *m, int counted)
{
    if (m->dcursor >= m->dndg) {
        m->dndg = m->dcursor = 0;
        m->au_iv_ms = 0;
        return;
    }
    if (counted) m->spread_overruns++;
    while (m->dcursor < m->dndg) {
        mux_dg_write(m, m->dbuf + (usize_t)m->dcursor * (usize_t)m->drow,
                     (int)m->dlen[m->dcursor]);
        m->dcursor++;
    }
    emit_complete(m);
}

/* Wake at the next datagram deadline or the control polling limit, whichever
 * comes first. */
static u64 emit_timeout_ns(Mux *m)
{
    const u64 cap = 2000000ull;              /* 2 ms maximum poll interval */
    u64 now, due;
    if (m->dcursor >= m->dndg) return cap;
    now = now_ns();
    if (m->au_iv_ms && now > m->au_t0_ns + m->au_iv_ms * 1000000ull) return 0;
    due = emit_due_ns(m, m->dcursor);
    if (due <= now) return 0;                /* due now: do not block at all */
    return (due - now) < cap ? (due - now) : cap;
}

/* Use null packets (PID 0x1FFF) to fill the final RTP payload without adding
 * data to the video elementary stream. */
static void mux_push_null(Mux *m)
{
    u8 pkt[TS_LEN];
    pkt[0] = 0x47;
    pkt[1] = 0x1F; pkt[2] = 0xFF;           /* PID 0x1FFF */
    pkt[3] = 0x10;                          /* payload only */
    memset(pkt + 4, 0xFF, TS_LEN - 4);
    mux_push(m, pkt);
}

/* Finish each access unit on a datagram boundary. Pad the last payload to the
 * fixed packet count rather than including the next picture. */
static void mux_end_au(Mux *m)
{
    while (m->ndg != 0) mux_push_null(m);
}

static void mux_au(Mux *m, const u8 *au, int len, int idr)
{
    u8 pkt[TS_LEN];
    u64 ms = now_ms();
    /* Timestamp the frame arriving at the mux, after the jitter buffer.
     * Two releases in one millisecond still need distinct presentation times. */
    u64 pts90k = m->base_ticks + (ms - m->t0_ms) * 90ull;
    if (pts90k <= m->pts_last) pts90k = m->pts_last + 1;
    m->pts_last = pts90k;
    if (idr || !m->last_psi_ms || ms - m->last_psi_ms >= 500) {
        pack_pat(pkt, m->tsid, m->pmt_pid, m->cc_pat++ & 0x0F);
        mux_push(m, pkt);
        pack_pmt(pkt, m->pmt_pid, m->pcr_pid, m->es_pid, m->cc_pmt++ & 0x0F);
        mux_push(m, pkt);
        m->last_psi_ms = ms;
    }

    u8 es[2048];
    int hn = pes_header(es, pts90k);
    /* Refresh the clock at each random access point as well as on the
     * regular 100 ms schedule. An early IDR starts a new interval. */
    int want_pcr = idr || !m->last_pcr_ms || ms - m->last_pcr_ms >= 100;
    int room = (want_pcr ? 176 : 182) - hn;
    int first = len < room ? len : room;
    memcpy(es + hn, au, (usize_t)first);
    pack_ts(pkt, m->es_pid, 1, m->cc_es++ & 0x0F, es, hn + first, want_pcr, pts90k, 1);
    if (want_pcr)
        m->last_pcr_ms = idr || !m->last_pcr_ms || ms - m->last_pcr_ms >= 200
                       ? ms : m->last_pcr_ms + 100;
    /* Advance the payload cursor before a push can close the datagram. */
    m->au_done += (u64)(unsigned)first;
    mux_push(m, pkt);

    int off = first;
    while (off < len) {
        int n = len - off;
        if (n > 184) n = 184;
        pack_ts(pkt, m->es_pid, 0, m->cc_es++ & 0x0F, au + off, n, 0, 0, 0);
        m->au_done += (u64)(unsigned)n;
        mux_push(m, pkt);
        off += n;
    }
    mux_end_au(m);
}

/* ------------------------------------------------------- Annex-B AU splitter */
/* ISO 14496-10 7.4.1.2.4: a new AU begins at an AUD, or at any NAL that follows
 * a VCL NAL in the current AU.  SPS/PPS preceding the first slice belong to the
 * AU being opened, so they must not split it.  (The socket input needs none of
 * this: there each message is already exactly one AU.) */
static int nal_is_new_au(u8 h, int have_slice)
{
    int t = h & 0x1F;
    if (t == 9) return 1;
    if (!have_slice) return 0;
    if (t == 7 || t == 8 || t == 6) return 1;
    if (t == 1 || t == 5) return 1;
    return 0;
}

static u8 *avcc_to_annexb(const u8 *d, usize_t n, usize_t *outlen);

static int split_annexb(const u8 *d, usize_t n, const u8 **aus, int *alen, int maxau)
{
    usize_t i = 0; int naus = 0;
    usize_t au_start = 0; int have_slice = 0, started = 0;
    while (i + 3 <= n) {
        if (d[i] == 0 && d[i+1] == 0 && d[i+2] == 1) {
            usize_t sc = i;
            while (sc > 0 && d[sc-1] == 0) sc--;
            int hdr = (int)(i + 3);
            if (hdr < (int)n) {
                u8 h = d[hdr];
                if (!started) { au_start = sc; started = 1; }
                else if (nal_is_new_au(h, have_slice)) {
                    usize_t sz = sc - au_start;
                    if (sz && naus < maxau) { aus[naus] = d + au_start; alen[naus] = (int)sz; naus++; }
                    au_start = sc; have_slice = 0;
                }
                if ((h & 0x1F) == 1 || (h & 0x1F) == 5) {
                    int n2 = (int)(n - (usize_t)hdr - 1);
                    if (n2 > 0 && (d[hdr+1] & 0x80)) have_slice = 1;
                }
            }
            i += 3;
        } else i++;
    }
    if (started && au_start < n && naus < maxau) {
        aus[naus] = d + au_start; alen[naus] = (int)(n - au_start); naus++;
    }
    return naus;
}

/* AF_UNIX records do not necessarily coincide with PES boundaries. Cache
 * non-VCL records and prepend the required parameter sets to the next picture
 * so each PES carries a complete access unit. Replace repeated SPS/PPS records
 * rather than accumulating them indefinitely. */
#define CFG_CAP_MAX (256u * 1024u)

typedef struct { u8 *b; usize_t len, cap; int has_sps, has_pps; } Cfg;

static int nal_scan(const u8 *d, usize_t n, int *has_vcl, int *has_sps, int *has_pps)
{
    usize_t i = 0;
    *has_vcl = *has_sps = *has_pps = 0;
    while (i + 3 <= n) {
        if (d[i] == 0 && d[i+1] == 0 && d[i+2] == 1) {
            usize_t hdr = i + 3;
            if (hdr < n) {
                int t = d[hdr] & 0x1F;
                if (t == 1 || t == 5) *has_vcl = 1;
                else if (t == 7)      *has_sps = 1;
                else if (t == 8)      *has_pps = 1;
            }
            i = hdr;
        } else i++;
    }
    return 0;
}

static int cfg_put(Cfg *c, const u8 *d, usize_t n)
{
    if (c->len + n > CFG_CAP_MAX) { c->len = 0; c->has_sps = c->has_pps = 0; }
    if (c->len + n > c->cap) {
        usize_t nc = (c->len + n) * 2;
        u8 *nb = (u8 *)realloc(c->b, nc);
        if (!nb) return -1;
        c->b = nb; c->cap = nc;
    }
    memcpy(c->b + c->len, d, n); c->len += n;
    return 0;
}

/* Offset of the LAST start code in `d` whose NAL is `type`; `n` when absent. */
static usize_t last_nal_of(const u8 *d, usize_t n, int type)
{
    usize_t i = 0, found = n;
    while (i + 3 <= n) {
        if (d[i] == 0 && d[i+1] == 0 && d[i+2] == 1) {
            usize_t sc = i;
            while (sc > 0 && d[sc-1] == 0) sc--;
            if (i + 3 < n && (d[i+3] & 0x1F) == type) found = sc;
            i += 3;
        } else i++;
    }
    return found;
}

/* returns 1 when the record was absorbed as a pending header (nothing to send) */
/* Report parameter changes separately so repeated headers do not trigger a
 * stream reconfiguration. */
static int cfg_absorb(Cfg *c, const u8 *rec, usize_t len, int *changed)
{
    int vcl, sps, pps;
    nal_scan(rec, len, &vcl, &sps, &pps);
    if (vcl) return 0;                                 /* caller emits it       */
    if (sps) {
        /* Keep exactly ONE sequence header: if the record carries several
         * SPS/PPS pairs (an over-eager feeder, or a stream that repeats them),
         * the active one is the LAST -- drop everything before it.  The ECU has
         * only ever been fed one header per access unit. */
        usize_t off = last_nal_of(rec, len, 7);
        if (off > 0 && off < len) { rec += off; len -= off; }
    }
    /* Compare with the cached parameter sets before replacing them. */
    *changed = !(c->len == len && len > 0 && memcmp(c->b, rec, len) == 0);
    if (sps || pps) {
        /* A new/refreshed sequence header supersedes the pending one. */
        if (c->len && ((sps && c->has_sps) || (pps && c->has_pps))) {
            c->len = 0; c->has_sps = c->has_pps = 0;
        }
    }
    if (cfg_put(c, rec, len) < 0) { *changed = 0; return 1; }  /* OOM: drop, do not die */
    if (sps) c->has_sps = 1;
    if (pps) c->has_pps = 1;
    return 1;
}

static void cfg_reset(Cfg *c) { c->len = 0; c->has_sps = c->has_pps = 0; }

/* Re-acquire decoder state after a discontinuity. */
#define MAX_PENDING (512u * 1024u)

static int au_has_idr(const u8 *d, usize_t n)
{
    return last_nal_of(d, n, 5) != n;          /* a type-5 NAL is present */
}

/* Only the header prefixes are needed to resolve IDR -> PPS -> SPS. Read
 * bounded unsigned Exp-Golomb fields, excluding Annex-B emulation escapes. */
typedef struct { const u8 *p, *end; unsigned bits, byte, zeros; } Bits;

static int get_bit(Bits *b)
{
    if (!b->bits) {
        if (b->p == b->end) return -1;
        if (b->zeros == 2 && *b->p == 3) {
            if (++b->p == b->end) return -1;
            b->zeros = 0;
        }
        b->byte = *b->p++;
        b->zeros = b->byte ? 0 : b->zeros + 1;
        b->bits = 8;
    }
    return (b->byte >> --b->bits) & 1;
}

static int read_ue(Bits *b)
{
    int n = 0, v = 1, bit;
    while ((bit = get_bit(b)) == 0)
        if (++n > 16) return -1;
    if (bit < 0) return -1;
    while (n--) {
        bit = get_bit(b);
        if (bit < 0) return -1;
        v = 2 * v + bit;
    }
    return v - 1;
}

static int decodable_start(const u8 *d, usize_t n)
{
    int sps = -1, pps = -1;
    usize_t i = 0;
    while (i + 3 < n) {
        if (d[i] || d[i+1] || d[i+2] != 1) { i++; continue; }
        i += 3;
        u8 hdr = d[i++];
        int type = hdr & 31;
        if (hdr & 0x80 || (type >= 1 && type <= 4)) return 0;
        if (type != 5 && type != 7 && type != 8) continue;
        if (!(hdr & 0x60)) return 0;
        usize_t end = i;
        while (end + 2 < n && (type != 5 || end-i < 32) && (d[end] || d[end+1] || d[end+2] != 1)) end++;
        if (end + 2 >= n) end = n;
        while (end > i && !d[end-1]) end--;
        Bits b = {d+i, d+end, 0, 0, 0};
        if (type == 7) {
            if (end-i < 5 || !d[i] || (d[i+1] & 3) || !d[i+2]) return 0;
            b.p += 3;
            sps = read_ue(&b);
            if (sps < 0 || sps > 31) return 0;
            pps = -1;
        } else if (type == 8) {
            if (end-i < 3 || sps < 0) return 0;
            pps = read_ue(&b);
            if (pps < 0 || pps > 255 || read_ue(&b) != sps) return 0;
        } else {
            if (pps < 0 || read_ue(&b) != 0) return 0;
            int slice = read_ue(&b);
            return (slice == 2 || slice == 7) && read_ue(&b) == pps && b.p < b.end;
        }
        i = end;
    }
    return 0;
}

static long pending_bytes(int fd)
{
    int avail = 0;
    if (ioctl(fd, (unsigned long)FIONREAD_, &avail) < 0) return -1;
    return (long)avail;
}

static u8 *avcc_to_annexb(const u8 *d, usize_t n, usize_t *outlen)
{
    usize_t cap = n + 1024, o = 0, i = 0;
    u8 *b = (u8 *)malloc(cap);
    if (!b) return (u8 *)0;
    while (i + 4 <= n) {
        u32 l = ((u32)d[i] << 24) | ((u32)d[i+1] << 16) | ((u32)d[i+2] << 8) | d[i+3];
        i += 4;
        if (l == 0 || i + l > n) break;
        if (o + 4 + l > cap) {
            cap = (o + 4 + l) * 2;
            b = (u8 *)realloc(b, cap);
            if (!b) return (u8 *)0;
        }
        b[o++] = 0; b[o++] = 0; b[o++] = 0; b[o++] = 1;
        memcpy(b + o, d + i, l); o += l; i += l;
    }
    *outlen = o;
    return b;
}

static int read_all_fd(int fd, u8 **buf, usize_t *len)
{
    usize_t cap = 1 << 20, n = 0;
    u8 *b = (u8 *)malloc(cap);
    if (!b) return -1;
    for (;;) {
        if (n + 65536 > cap) {
            cap *= 2; b = (u8 *)realloc(b, cap);
            if (!b) return -1;
        }
        long r = read(fd, b + n, 65536);
        if (r < 0) return -1;
        if (r == 0) break;
        n += (usize_t)r;
    }
    *buf = b; *len = n;
    return 0;
}

/* Sample the factory multicast stream for the RTP sequence and 90 kHz clock
 * used during takeover. Optional file output preserves raw datagrams. */
typedef struct { u8 addr[16]; unsigned idx; } mreq_t;

/* poll()'s struct, spelled out in both builds (the freestanding one has no
 * <poll.h>).  Used by the pacer loop and by probe's wall-clock bound. */
typedef struct { int fd_; short ev_, rev_; } pfd_t;

/* Linux ppoll accepts nanosecond timeouts. Round up to the next millisecond on
 * hosts that only provide poll. */
#if defined(MIB3_UNIT_AARCH64) || defined(__linux__)
#define PPOLL_(p, n, ts) ppoll((void *)(p), (unsigned long)(n), (const void *)(ts), 0)
#else
static int mib3_ppoll(pfd_t *p, usize_t n, const tspec_t *ts)
{
    int ms = 0;
    if (ts) ms = (int)(ts->SEC_ * 1000 + (ts->NSEC_ + 999999) / 1000000);
    return poll((void *)p, n, ms);
}
#define PPOLL_(p, n, ts) mib3_ppoll((p), (n), (ts))
#endif

/* The factory map carries both PCR and video PES on PID 17. Keep the
 * timestamp of the clock sample, not the end of the capture window. */
typedef struct {
    u64 seq, ticks, ms;
} Seed;

static int video_clock(const u8 *ts, u64 *ticks)
{
    if (ts[0] != 0x47 || (ts[1] & 0x9f) || ts[2] != DEF_ES_PID) return 0;
    unsigned off = 4;
    if (ts[3] & 0x20) {
        off += 1 + ts[4];
        if (off > TS_LEN) return 0;
        if (ts[4] >= 7 && (ts[5] & AF_PCR)) {
            *ticks = ((u64)ts[6] << 25) | ((u64)ts[7] << 17) | ((u64)ts[8] << 9)
                   | ((u64)ts[9] << 1) | (ts[10] >> 7);
            return 1;
        }
    }
    if (!(ts[1] & 0x40) || !(ts[3] & 0x10) || off + 14 > TS_LEN) return 0;
    const u8 *p = ts + off;
    if (p[0] || p[1] || p[2] != 1 || !(p[7] & 0x80) || p[8] < 5 ||
        !(p[9] & p[11] & p[13] & 1)) return 0;
    *ticks = ((u64)(p[9] & 14) << 29) | ((u64)p[10] << 22)
           | ((u64)(p[11] & 0xfe) << 14) | ((u64)p[12] << 7) | (p[13] >> 1);
    return 1;
}

static int probe(const char *dst, int port, const char *out, int count, int seconds,
                 int video_only, int seed)
{
    char host[128]; const char *ifname = DEF_IFACE;
    usize_t dl = strlen(dst); if (dl >= sizeof host) dl = sizeof host - 1;
    memcpy(host, dst, dl); host[dl] = 0;
    for (usize_t k = 0; k < dl; k++) if (host[k] == '%') { host[k] = 0; ifname = host + k + 1; break; }

    int fd = socket(AF_INET6_, SOCK_DGRAM_, 0);
    if (fd < 0) { say("probe: socket failed"); return 1; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET_, SO_REUSEPORT_, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET_, SO_REUSEADDR_, &one, sizeof one);

    in6_t a; memset(&a, 0, sizeof a);
    a.FAMILY_ = AF_INET6_; a.PORT_ = htons((u16)port); SLEN_SET6(a);
    if (bind(fd, (const void *)&a, sizeof a) < 0) { say("probe: bind failed"); return 1; }

    mreq_t mr; memset(&mr, 0, sizeof mr);
    if (inet_pton(AF_INET6_, host, mr.addr) != 1) { say("probe: bad group"); return 1; }
    mr.idx = if_nametoindex(ifname);
    if (setsockopt(fd, IPPROTO_IPV6_, IPV6_JOIN_GROUP_, &mr, (unsigned)sizeof mr) < 0) {
        say("probe: join failed"); return 1;
    }
    say("probe: joined "); say(host); say(" port "); say_int("", port);

    int ofd = -1;
    if (out && !strncmp(out, "file:", 5)) ofd = open(out + 5, O_WRONLY_ | O_CREAT_ | O_TRUNC_, 0644);

    u8 buf[4096];
    long n = 0; u64 first_seq = 0, last_seq = 0, ssrc = 0; int have = 0;
    u64 t_start = now_ms(); u64 skipped = 0;
    Seed sample = {0};
    while (count < 0 || n < count) {
        /* In video-only mode, exclude idle PT=98 beacons from the capture
         * quota. */
        pfd_t pfd; pfd.fd_ = fd; pfd.ev_ = 1; pfd.rev_ = 0;
        int pr = poll((void *)&pfd, 1, 200);
        /* Check elapsed time even when the socket stays readable. Non-video
         * traffic can keep waking poll without advancing the sample count. */
        if (seconds > 0 && now_ms() - t_start >= (u64)seconds * 1000ull) {
            say("probe: window elapsed ("); say_int("", seconds); say(" s)\n");
            break;
        }
        if (pr == 0) continue;
        if (pr < 0) break;
        long r = read(fd, buf, sizeof buf);
        if (r <= 0) break;
        if (r < RTP_LEN + TS_LEN) continue;
        if (video_only && (buf[1] & 0x7f) != 33) { skipped++; continue; }
        u64 seq = ((u64)buf[2] << 8) | buf[3];
        u64 ss  = ((u64)buf[8] << 24) | ((u64)buf[9] << 16) | ((u64)buf[10] << 8) | buf[11];
        if (seed) {
            if (buf[0] != 0x80 || (buf[1] & 0x7f) != 33 ||
                (r - RTP_LEN) % TS_LEN || (have && ss != ssrc)) continue;
            for (long off = RTP_LEN; off + TS_LEN <= r; off += TS_LEN) {
                if (video_clock(buf + off, &sample.ticks)) sample.ms = now_ms();
            }
            sample.seq = seq;
        }
        if (!have) { first_seq = seq; ssrc = ss; have = 1; }
        last_seq = seq; n++;
        if (ofd >= 0) write_raw(ofd, buf, (usize_t)r);
        if (n == 1) {
            say("probe: first datagram rtp="); 
            char hx[40]; int k = 0; const char *H = "0123456789abcdef";
            for (int i = 0; i < 12; i++) { hx[k++] = H[buf[i] >> 4]; hx[k++] = H[buf[i] & 15]; }
            hx[k++] = '\n'; write_raw(STDERR_, hx, k);
        }
    }
    if (seed) {
        close(fd);
        if (ofd >= 0) close(ofd);
        if (!sample.ms) return 1;
        char b[64]; int k_ = 0;
        PUB_INT(sample.seq); PUB_STR(" "); PUB_INT(sample.ticks); PUB_STR(" "); PUB_INT(sample.ms);
        b[k_++] = '\n';
        return write(1, b, k_) == k_ ? 0 : 1;
    }
    { u64 el = now_ms() - t_start;
      say("probe: datagrams="); say_int("", n);
      say("probe: elapsed_ms="); say_int("", (long)el);
      if (el > 0) {
          say("probe: datagrams per second=");
          say_int("", (long)((n * 1000ull) / el));
      }
      /* Report count-limited captures separately from complete time windows. */
      if (seconds > 0 && el + 50 < (u64)seconds * 1000ull) {
          say("probe: COUNT CAP HIT before the window elapsed -- TRUNCATED; do not read the count as a rate\n");
      }
    }
    if (video_only) { say("probe: skipped non-video="); say_int("", (long)skipped); }
    say("probe: seq first="); say_int("", (long)first_seq);
    say("probe: seq last=");  say_int("", (long)last_seq);
    say("probe: ssrc=");      say_int("", (long)ssrc);
    (void)seconds;
    if (ofd >= 0) close(ofd);
    close(fd);
    return 0;
}

/* Bound jitter buffer memory independently of the target depth, which varies
 * with the input rate. */
#define QCAP 64
#define QMAXDRAIN 40
/* Limit the payload rate during catch-up so a backlog cannot turn into a burst
 * of full-size UDP datagrams. */
#define OUT_RATE_B_PER_MS 2000u
/* Accelerate release when the oldest queued frame exceeds this age. */
#define LAT_CAP_MS 400u

typedef struct {
    Mux *m;
    u64 frame;
    u64 iv_ms;                /* release interval to spread the AU over (0=no) */
} Pace;

/* Track arrival and emission intervals independently. The difference between
 * their distributions separates source jitter from scheduling jitter. */
#define CAD_N 128
static u64 cad_arr[CAD_N]; static int cad_arr_i, cad_arr_n;
static u64 cad_emi[CAD_N]; static int cad_emi_i, cad_emi_n;
static u64 cad_last_emi_ms;
static u64 cad_seq_last, cad_seq_gaps, cad_seq_lost;
static u32 g_spread_pct = 60;   /* --spread-pct: % of the interval to spread an AU over */

static void cad_push(u64 *ring, int *idx, int *cnt, u64 v)
{
    ring[*idx & (CAD_N - 1)] = v;
    (*idx)++;
    if (*idx > CAD_N - 1) *cnt = CAD_N; else if (*cnt < CAD_N) (*cnt)++;
}

/* p50/p95/max over the *cnt populated slots (a wrapped ring is still the right
 * SET of values; percentiles need no order). */
static void cad_pct(const u64 *ring, int cnt, u64 *p50, u64 *p95, u64 *mx)
{
    u64 t[CAD_N]; int i, j;
    if (cnt <= 0) { *p50 = *p95 = *mx = 0; return; }
    for (i = 0; i < cnt; i++) t[i] = ring[i];
    for (i = 1; i < cnt; i++) {
        u64 v = t[i]; j = i - 1;
        while (j >= 0 && t[j] > v) { t[j + 1] = t[j]; j--; }
        t[j + 1] = v;
    }
    *p50 = t[cnt / 2];
    *p95 = t[(cnt * 95) / 100];
    *mx  = t[cnt - 1];
}

static void pace_emit(Pace *p, const u8 *au, usize_t len, int idr)
{
    {   /* emit-rhythm sample: this is called once per access unit, from every
         * path (clock, catch-up, depth drain), so it sees what actually left. */
        u64 nowe = now_ms();
        if (cad_last_emi_ms && nowe >= cad_last_emi_ms && nowe - cad_last_emi_ms <= 1000)
            cad_push(cad_emi, &cad_emi_i, &cad_emi_n, nowe - cad_last_emi_ms);
        cad_last_emi_ms = nowe;
    }

    /* Finish the previous access unit before reusing its datagram buffer. */
    if (!p->iv_ms) p->m->spread_skipped++;   /* no requested spread interval */
    if (p->m->dndg) {
        /* Count a forced drain only for packets still pending after servicing
         * all deadlines that have already elapsed. */
        emit_pump(p->m, now_ns());
        if (p->m->dndg) emit_drain(p->m, 1);
    }
    p->m->dndg = p->m->dcursor = 0;
    p->m->overrun_seen = 0;
    p->m->au_t0_ns   = now_ns();
    /* Reserve part of each frame interval for scheduling jitter before the next
     * access unit. */
    p->m->au_iv_ms   = p->iv_ms ? ((u64)p->iv_ms * (u64)g_spread_pct) / 100u : 0;
    if (p->iv_ms && p->m->au_iv_ms < 1) p->m->au_iv_ms = 1;
    /* Extend the spread interval for large frames, including during catch-up. */
    { u64 floor_ms = (u64)len / (u64)OUT_RATE_B_PER_MS;
      if (floor_ms < 1) floor_ms = 1;
      if (p->m->au_iv_ms < floor_ms) p->m->au_iv_ms = floor_ms; }
    p->m->au_payload = (u64)len;
    p->m->au_done    = 0;
    p->m->au_failed = 0;
    p->m->au_opens_gate = !g_ready && g_conn && decodable_start(au, len);

    mux_au(p->m, au, (int)len, idr);
    if (!p->m->dndg) emit_complete(p->m);  /* immediate writes only */
    /* au_iv_ms is deliberately NOT cleared here: it is the budget the pump needs
     * until the last datagram is out (emit_pump/emit_drain clear it).  Every path
     * that muxes without pace_emit (file mode) leaves it 0, so it writes
     * immediately exactly as before. */
    p->frame++;
}

/* -------------------------------------------------------------------- main */
/* Bound the access-unit index for file input. Live input uses the jitter queue
 * instead. */
#define MAXAU (1 << 14)
static const u8 *aus[MAXAU];
static int alen[MAXAU];

/* Monitor control protocol: bind <port> [<last_seq> <clock90k> <sample_ms>] or
 * unbind. Poll at most every 100 ms and apply only changes to the command text.
 * UDP ownership is independent of the receiver connection. */
static char g_host[128];
static const char *g_ifname = DEF_IFACE;
static int  g_dport = DEF_PORT;
static int  g_sport = 0;
static const char *g_src = 0;

static int udp_open(void)
{
    int fd = socket(AF_INET6_, SOCK_DGRAM_, 0);
    if (fd < 0) { say("socket() failed\n"); return -1; }
    unsigned idx = if_nametoindex(g_ifname);
    if (!idx || setsockopt(fd, IPPROTO_IPV6_, IPV6_MULTICAST_IF_, &idx, sizeof idx) < 0) {
        say("cannot select multicast interface: "); say(g_ifname); say("\n");
        close(fd); return -1;
    }
#ifdef SO_PRIORITY_
    /* MU1940 maps socket priority directly to the VLAN priority bits. */
    int priority = 3;
    if (setsockopt(fd, SOL_SOCKET_, SO_PRIORITY_, &priority, sizeof priority) < 0) {
        say("cannot set cluster socket priority\n"); close(fd); return -1;
    }
    if (setsockopt(fd, SOL_SOCKET_, SO_BINDTODEVICE_, g_ifname, (unsigned)strlen(g_ifname)) < 0) {
        say("cannot bind cluster socket to "); say(g_ifname); say("\n");
        close(fd); return -1;
    }
#endif
    int hop = 255;
    if (setsockopt(fd, IPPROTO_IPV6_, IPV6_MULTICAST_HOPS_, &hop, sizeof hop) < 0) {
        close(fd); return -1;
    }
    { int lou = 1;  setsockopt(fd, IPPROTO_IPV6_, IPV6_MULTICAST_LOOP_, &lou, sizeof lou); }
    if (g_sport > 0 || (g_src && *g_src)) {
        /* The cluster filters by source port. A failed bind must not fall back
         * to an ephemeral port. */
        in6_t s; memset(&s, 0, sizeof s);
        s.FAMILY_ = AF_INET6_; s.PORT_ = htons((u16)g_sport); SLEN_SET6(s);
        if (g_src && *g_src && inet_pton(AF_INET6_, g_src, &s.ADDR_) != 1) {
            say("bad --src\n"); close(fd); return -1; }
        if (bind(fd, (const void *)&s, sizeof s) < 0) {
            say("SPORT_BUSY: cannot bind source port "); say_int("", g_sport);
            say("  (multi-screen-server still holds it -- park it first)\n");
            close(fd); return -2;
        }
        if (g_sport > 0) { say("bound source port "); say_int("", g_sport); say("\n"); }
    }
    { in6_t d; memset(&d, 0, sizeof d);
      d.FAMILY_ = AF_INET6_; d.PORT_ = htons((u16)g_dport); SLEN_SET6(d);
#if defined(__APPLE__) && !defined(MIB3_UNIT_AARCH64)
      /* Darwin needs the destination scope for route selection at connect(). */
      d.sin6_scope_id = idx;
#endif
      if (inet_pton(AF_INET6_, g_host, &d.ADDR_) != 1) { say("bad --dst\n"); close(fd); return -1; }
      if (connect(fd, (const void *)&d, sizeof d) < 0) {
          say("connect failed\n"); close(fd); return -1; } }
    say("-> "); say(g_host); say(" port "); say_int("", g_dport); say("\n");
    return fd;
}

static char g_ctl_path[112];
static char g_ctl_last[64];
static u64  g_ctl_last_ms;
static int  g_ctl_port;          /* the port named by the last "bind <port>" */
static Seed g_ctl_seed;

static int ctl_number(const char **text, u64 limit, u64 *value)
{
    const char *p = *text;
    while (*p == ' ') p++;
    if (*p < '0' || *p > '9') return 0;
    u64 n = 0;
    do {
        n = n * 10 + (*p++ - '0');
        if (n > limit) return 0;
    } while (*p >= '0' && *p <= '9');
    *text = p;
    *value = n;
    return 1;
}

/* 0 = nothing new, 1 = bind, 2 = unbind, -1 = unrecognised (never acted on) */
static int ctl_poll(void)
{
    char b[sizeof g_ctl_last]; int fd; long n; int k; int action = 0;
    if (!g_ctl_path[0]) return 0;
    if (now_ms() - g_ctl_last_ms < 100) return 0;
    g_ctl_last_ms = now_ms();
    fd = open(g_ctl_path, O_RDONLY_);
    if (fd < 0) return 0;
    n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return 0;
    b[n] = 0;
    for (k = 0; k < (int)n; k++) if (b[k] == '\n' || b[k] == '\r') b[k] = 0;
    if (!strcmp(b, g_ctl_last)) return 0;
    { int m; for (m = 0; m < (int)sizeof g_ctl_last - 1 && b[m]; m++) g_ctl_last[m] = b[m];
      g_ctl_last[m] = 0; }
    if (!strncmp(b, "bind", 4)) {
        /* Each bind command identifies the current native source port. */
        const char *p = b + 4;
        u64 port;
        Seed seed = {0};
        if (ctl_number(&p, 65535, &port) && port &&
            (!*p || (ctl_number(&p, 65535, &seed.seq) &&
                     ctl_number(&p, 0x1ffffffffull, &seed.ticks) &&
                     ctl_number(&p, g_ctl_last_ms, &seed.ms) && !*p))) {
            g_ctl_port = (int)port;
            g_ctl_seed = seed;
            action = 1;
        } else { say("ctl: 'bind' without a valid port -- ignored\n"); action = -1; }
    }
    else if (!strncmp(b, "unbind", 6)) action = 2;
    else { say("ctl: unrecognised command -- ignored\n"); action = -1; }
    return action;
}

static void output_bind(Mux *m)
{
    int fd;
    if (m->out_fd >= 0) return;
    if (g_ctl_port > 0) g_sport = g_ctl_port;
    fd = udp_open();
    if (fd < 0) { say("ctl: bind did not happen\n"); return; }
    if (g_ctl_seed.ms) {
        /* Reserve sequence space for packets sent during detachment. Anchor the
         * media clock to the sample time so the IDR wait advances it too. */
        m->seq = (u16)(g_ctl_seed.seq + 10);
        m->t0_ms = g_ctl_seed.ms;
        m->base_ticks = m->pts_last = g_ctl_seed.ticks;
    }
    m->out_fd = fd;
    m->dndg = m->dcursor = 0;
    g_bound = g_sport;
    g_ready = 0;                 /* the gate re-arms: start on a fresh IDR */
    say("ctl: PORT OURS\n");
    state_maybe(1);
}

static void output_unbind(Mux *m)
{
    if (m->out_fd < 0) return;
    close(m->out_fd);
    m->out_fd = -1;
    m->dndg = m->dcursor = 0;
    g_bound = 0;
    g_ready = 0;
    say("ctl: port released\n");
    state_maybe(1);
}

int mib3_run(int argc, char **argv) __attribute__((used));
int mib3_run(int argc, char **argv)
{
    const char *in = "unix:" MIB3_HELP_SOCK_DEFAULT;
    const char *dst = DEF_DST, *src = 0, *out = 0, *infmt = "annexb";
    int port = DEF_PORT, loop = 0, realtime = 0, fps = 30, do_probe = 0, probe_n = -1;
    int probe_secs = 0, probe_video = 0, seed = 0;
    int jit_ms = 300;              /* initial jitter buffer depth in milliseconds */
    int sport = 0;
    const char *conn_path = DEF_CONN_STATE;   /* see conn_state() above */
    const char *ctl_path = DEF_CTL;           /* "bind <port>" | "unbind"    */
    int monitor = 0;      /* --monitor: own the AU socket, emit only when told */
    int nofold = 0;      /* emit parameter records separately */
    int noidr = 0;       /* allow output before an IDR */
    Mux m; memset(&m, 0, sizeof m);
    m.npk = DEF_NDGRAM; m.ssrc = DEF_SSRC;
    m.tsid = DEF_TSID; m.pmt_pid = DEF_PMT_PID; m.es_pid = DEF_ES_PID; m.pcr_pid = DEF_PCR_PID;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = (i + 1 < argc) ? argv[i+1] : 0;
        if (!strcmp(a, "--in") && v) { in = v; i++; }
        else if (!strcmp(a, "--in-fmt") && v) { infmt = v; i++; }
        else if (!strcmp(a, "--dst") && v) { dst = v; i++; }
        else if (!strcmp(a, "--src") && v) { src = v; i++; }
        else if (!strcmp(a, "--port") && v) { port = atoi(v); i++; }
        else if (!strcmp(a, "--sport") && v) {
            if (!strcmp(v, "auto")) {
                say("--sport auto is unsupported; pass --sport <port> using the native UDP source port.\n");
                return 2;
            }
            sport = atoi(v); i++;
        }
        else if (!strcmp(a, "--out") && v) { out = v; i++; }
        else if (!strcmp(a, "--conn-state") && v) { conn_path = v; i++; }
        else if (!strcmp(a, "--ctl") && v) { ctl_path = v; i++; }
        else if (!strcmp(a, "--monitor")) monitor = 1;
        else if (!strcmp(a, "--pkts-per-dgram") && v) { m.npk = atoi(v); i++; }
        else if (!strcmp(a, "--ssrc") && v) { m.ssrc = (u32)atoi(v); i++; }
        else if (!strcmp(a, "--tsid") && v) { m.tsid = atoi(v); i++; }
        else if (!strcmp(a, "--pmt-pid") && v) { m.pmt_pid = atoi(v); i++; }
        else if (!strcmp(a, "--es-pid") && v) { m.es_pid = atoi(v); m.pcr_pid = atoi(v); i++; }
        else if (!strcmp(a, "--fps") && v) { fps = atoi(v); i++; }
        else if (!strcmp(a, "--loop")) loop = 1;
        else if (!strcmp(a, "--realtime")) realtime = 1;
        else if (!strcmp(a, "--probe")) do_probe = 1;
        else if (!strcmp(a, "--seed")) seed = 1;
        else if (!strcmp(a, "--no-fold")) nofold = 1;
        else if (!strcmp(a, "--no-idr-gate")) noidr = 1;
        else if (!strcmp(a, "--probe-count") && v) { probe_n = atoi(v); i++; }  /* -1 = unlimited (default) */
        else if (!strcmp(a, "--probe-secs") && v) { probe_secs = atoi(v); i++; }
        else if (!strcmp(a, "--probe-video-only")) probe_video = 1;
        else if (!strcmp(a, "--jit-ms") && v) { jit_ms = atoi(v); i++; }
        else if (!strcmp(a, "--no-jit")) jit_ms = 0;
        /* Fraction of the release interval used for datagram pacing. */
        else if (!strcmp(a, "--spread-pct") && v) { g_spread_pct = (u32)atoi(v); i++; }
        else { say("unknown arg"); return 2; }
    }
    if (m.npk < 1 || m.npk > MAX_PKTS) { say("bad --pkts-per-dgram"); return 2; }
    /* Clamp the spread fraction to avoid concentrating a frame into a short
     * burst or overlapping adjacent slots. */
    if (g_spread_pct < 20)  g_spread_pct = 20;
    if (g_spread_pct > 100) g_spread_pct = 100;
    /* Disable publication when --conn-state is off. */
    if (conn_path && *conn_path && strcmp(conn_path, "off") != 0) {
        usize_t cn = strlen(conn_path);
        if (cn < sizeof g_conn_path) { memcpy(g_conn_path, conn_path, cn); g_conn_path[cn] = 0; }
        else say("--conn-state: path too long, publisher disabled\n");
    }
    if (ctl_path && *ctl_path) {
        usize_t cn = strlen(ctl_path);
        if (cn < sizeof g_ctl_path) { memcpy(g_ctl_path, ctl_path, cn); g_ctl_path[cn] = 0; }
        else say("--ctl: path too long, control channel disabled\n");
    }
    /* Size the datagram buffer stride from the configured TS packet count. */
    m.drow = RTP_LEN + m.npk * TS_LEN;
    if (do_probe) return probe(dst, port, out, probe_n, probe_secs, probe_video, seed);

    if (out && !strncmp(out, "file:", 5)) {
        m.out_fd = open(out + 5, O_WRONLY_ | O_CREAT_ | O_TRUNC_, 0644);
        if (m.out_fd < 0) { say("cannot open out"); return 1; }
    } else {
        /* Destination as given: "%ifname" selects the egress interface. */
        { usize_t dl = strlen(dst); if (dl >= sizeof g_host) dl = sizeof g_host - 1;
          memcpy(g_host, dst, dl); g_host[dl] = 0;
          for (usize_t k = 0; k < dl; k++)
              if (g_host[k] == '%') { g_host[k] = 0; g_ifname = g_host + k + 1; break; } }
        g_dport = port;
        g_sport = sport;
        g_src   = src;
        if (monitor) {
            /* Monitor mode accepts input before the supervisor requests a UDP
             * bind. */
            m.out_fd = -1;
            say("monitor: AU socket only -- the port is taken on 'bind <port>'\n");
        } else {
            /* Standalone mode opens the output socket immediately. */
            int fd = udp_open();
            if (fd < 0) return (fd == -2) ? 3 : 1;
            m.out_fd = fd;
        }
    }

    int uni_mode = 0, ls = -1;
    if (!strncmp(in, "unix:", 5)) {
        un_t su; memset(&su, 0, sizeof su);
        su.UFAMILY_ = AF_UNIX_; SLEN_SETU(su);
        usize_t pl = strlen(in + 5); if (pl > 107) pl = 107;
        memcpy(su.UPATH_, in + 5, pl); su.UPATH_[pl] = 0;
        ls = socket(AF_UNIX_, SOCK_STREAM_, 0);
        if (ls < 0) { say("socket(unix) failed"); return 1; }
        unlink(su.UPATH_);
        if (bind(ls, (const void *)&su, sizeof su) < 0) { say("bind(unix) failed"); return 1; }
        /* The supervisor owns the AU socket path (root-owned CP_RUN) and any
         * label/mode its receiver needs. Create it private; the supervisor
         * decides who may connect. */
        chmod(su.UPATH_, 0600);
        listen(ls, 4);
        say("listening "); say(su.UPATH_); say(" (0600, re-accepting)\n");
        uni_mode = 1;
    }

    u8 *blob = 0; usize_t blen = 0;
    int naus = 0;
    if (!uni_mode) {
        int fd = (!strcmp(in, "-")) ? 0 : open(in, O_RDONLY_);
        if (fd < 0) { say("cannot open in"); return 1; }
        if (read_all_fd(fd, &blob, &blen) < 0) { say("read failed"); return 1; }
        if (fd) close(fd);
        if (!strcmp(infmt, "avcc")) {
            usize_t al = 0;
            u8 *ab = avcc_to_annexb(blob, blen, &al);
            if (!ab) { say("avcc convert failed"); return 1; }
            blob = ab; blen = al;
        }
        naus = split_annexb(blob, blen, aus, alen, MAXAU);
        say("access units: "); say_int("", naus);
        if (naus == 0) return 1;
    }

    m.t0_ms = now_ms();
    u64 frame = 0;
    static u8 *uo = 0; static usize_t ucap = 0;
    Cfg cfg; memset(&cfg, 0, sizeof cfg);
    int streaming = 0;                 /* start gate: 1 once params+IDR were emitted */
    /* Prepend SPS/PPS on IDRs and configuration changes. Repeating identical
     * parameter sets on every predicted frame can stall the cluster decoder. */
    int hdr_pending = 1;
    u64 held = 0, backlog = 0, backlog_aus = 0;

    if (!uni_mode) {
        for (;;) {
            const u8 *au = aus[frame % (u64)naus]; int n = alen[frame % (u64)naus];
            mux_au(&m, au, n, au_has_idr(au, (usize_t)n));
            frame++;

            if (realtime) {
                u64 want = m.t0_ms + frame * (1000000ull / (fps > 0 ? fps : 30)) / 1000ull;
                u64 cur = now_ms();
                if (want > cur) usleep((unsigned)((want - cur) * 1000ull));
            }
            if (!loop && frame >= (u64)naus) break;
        }
    } else {
        /* Accept subsequent receiver connections without resetting the
         * transport clock. Re-establish decoder state and PSI on each
         * connection. */
        say("pacer: jitter-buffer=ADAPTIVE (start ");
        say_num(jit_ms); say(" ms, grows on starvation, shrinks when idle)");
        say("  intra-frame release=ON (loop/ppoll, byte-proportional)\n");
        say("  spread-pct="); say_num((long)g_spread_pct);
        say("  (each AU is spread over this % of its interval; the remainder is\n"
            "   cushion so the next frame can start on time -- 100 = no cushion)\n");
        state_publish();            /* nothing is connected yet, say so at once */
        for (;;) {
            int uni = -1;
            /* Continue servicing unbind commands even when no receiver is
             * connected. */
            { pfd_t lp; tspec_t lts;
              lp.fd_ = ls; lp.ev_ = 1; lp.rev_ = 0;
              lts.SEC_ = 0; lts.NSEC_ = 200000000L;
              int pr = PPOLL_(&lp, 1, &lts);
              if (pr > 0 && (lp.rev_ & 1)) uni = accept(ls, 0, 0);
              { int act = ctl_poll();
                if (act == 1) output_bind(&m);
                else if (act == 2) output_unbind(&m); }
              state_maybe(0);
            }
            if (uni < 0) continue;
            /* Publish connection state independently of the first complete
             * access unit. */
            conn_state(1);
            m.last_psi_ms = m.last_pcr_ms = 0;
            m.feedback = (Feedback){.fd = uni};
            if (monitor && m.out_fd >= 0) request_keyframe(&m.feedback);
            cfg_reset(&cfg);            /* a fresh connection owes us a header   */
            hdr_pending = 1;            /* ...which must ride its next VCL AU     */
            streaming = 0;
            say("conn open  frame=");   say_int("", (long)frame);

            /* ---- PACER + IDLE FILL (see the block above) ---------------------- */
            u8 *qb[QCAP]; usize_t ql[QCAP]; usize_t qcap[QCAP];
            u8 qidr[QCAP];
            u64 qarr[QCAP];      /* arrival ms per queued AU (latency measurement) */
            int qh = 0, qn = 0;         /* ring head + count: never shift pointers */
            for (int k = 0; k < QCAP; k++) { qb[k] = 0; ql[k] = 0; qcap[k] = 0; }
            Pace pc; memset(&pc, 0, sizeof pc);
            pc.m = &m; pc.frame = frame;
            u64 next_emit = 0, gaps = 0, last_arrive = 0;
            /* Per-connection cadence window. */
            int  iv_band = 0;              /* consecutive out-of-band rate samples */
            u64 cad_win_ms = 0;
            u64 cad_prev_ov = 0, cad_prev_sk = 0, cad_prev_df = 0;
            u64 cad_prev_in = 0, cad_prev_out = 0;
            /* isochronous clock state (see the block in the poll loop) */
            u64 jit_started = 0, conn_t0 = 0, underruns = 0, overflow_drains = 0;
            int jit_tgt = 0;                     /* target depth, frames -- ADAPTIVE */
            int jit_min = 2, jit_max = 10;
            u64 rt_t0 = 0, rt_n = 0, iv_out = 0; /* arrival rate meter                */
            u64 starve_at = 0, last_shrink = 0, last_grow = 0;
            u64 lat_ring[64]; u64 lat_i = 0, lat_n = 0, lat_max = 0, lat_log_ms = 0;

            for (;;) {
                pfd_t pf; pf.fd_ = uni; pf.ev_ = 1; pf.rev_ = 0;
                if (m.feedback.pending) pf.ev_ |= 4; /* POLLOUT only for a queued 'K' */
                /* Use the next datagram deadline as the poll timeout so input
                 * remains readable between packet releases. */
                tspec_t pto;
                { u64 to = emit_timeout_ns(&m);
                  pto.SEC_  = (long)(to / 1000000000ull);
                  pto.NSEC_ = (long)(to % 1000000000ull); }
                int pr = PPOLL_(&pf, 1, &pto);
                int ready = (pr > 0 && (pf.rev_ & 1));
                if (pr > 0 && (pf.rev_ & (8 | 16 | 32))) break; /* ERR/HUP/NVAL */
                if (m.feedback.pending && (pf.rev_ & 4)) feedback_send(&m.feedback);

                /* Apply ownership changes in the loop that owns the jitter
                 * queue. */
                /* Publish input progress even while unbound. The supervisor
                 * needs fresh video before it can request takeover. */
                state_maybe(0);
                { int act = ctl_poll();
                  if (act == 1 && m.out_fd < 0) {
                      output_bind(&m);
                      if (m.out_fd >= 0) {
                          m.last_psi_ms = m.last_pcr_ms = 0;
                          request_keyframe(&m.feedback);
                          streaming = 0;         /* gate re-arms on a fresh IDR   */
                          hdr_pending = 1;
                          qh = qn = 0;
                      }
                  } else if (act == 2) {
                      output_unbind(&m);
                      streaming = 0;
                      qh = qn = 0;
                  }
                }

                /* Run the release clock on every poll iteration, independent of
                 * arrivals. The jitter queue absorbs short gaps; once empty,
                 * wait for new input rather than replaying predicted frames
                 * with duplicate frame numbers. */
                { u64 now2 = now_ms();

                  /* Estimate sustained frame cadence over a time window rather
                   * than extrapolating from individual burst intervals. */
                  if (rt_n && rt_t0) {
                      u64 win = now2 - rt_t0;
                      if (win >= 1000) {
                          u64 ivm = win / rt_n;
                          /* Ignore variations within 10%. Blend in a new
                           * interval only after two consecutive windows outside
                           * the band. */
                          if (!iv_out) {
                              iv_out = ivm;
                          } else {
                              u64 lo = iv_out - iv_out / 10;
                              u64 hi = iv_out + iv_out / 10;
                              if (ivm >= lo && ivm <= hi) {
                                  iv_band = 0;          /* noise: leave the clock alone */
                              } else if (++iv_band >= 2) {
                                  iv_out = (iv_out + ivm) / 2;   /* sustained shift */
                                  iv_band = 0;
                              }
                          }
                          if (iv_out < 10)  iv_out = 10;    /* 100 fps */
                          if (iv_out > 125) iv_out = 125;   /*   8 fps */
                          rt_t0 = now2; rt_n = 0;
                      }
                  }
                  /* Seed depth before the first arrival-rate window closes. */
                  if (!jit_tgt) {
                      u64 est = iv_out ? iv_out : 40;
                      jit_tgt = (int)((u64)(jit_ms ? jit_ms : 250) / est);
                  }
                  if (jit_tgt < 2)  jit_tgt = 2;
                  if (jit_tgt > jit_max) jit_tgt = jit_max;

                  /* Adjust frame spacing to regulate queue depth. Above target,
                   * scale the interval by target/depth; below target, lengthen
                   * it to refill the queue. */
                  u64 iv = iv_out ? iv_out : 40;
                  /* A 20% dead band prevents small depth changes from
                   * modulating the frame rate. Excessive frame age overrides
                   * the depth correction. */
                  if (jit_tgt > 0) {
                      u64 tgt     = (u64)jit_tgt;
                      u64 hi_band = tgt + tgt / 5;
                      u64 lo_band = tgt > (tgt / 5) ? tgt - tgt / 5 : 1;
                      if ((u64)qn > hi_band) {
                          u64 scaled = (iv_out ? iv_out : 40) * tgt / (u64)qn;
                          if (scaled < 2) scaled = 2;
                          iv = scaled;
                      } else if ((u64)qn < lo_band) {
                          iv = iv + iv / 8 + 1;
                      }
                  }
                  if (qn > 0 && (now2 - qarr[qh]) > (u64)LAT_CAP_MS) iv = 2;

                  if (!streaming) { jit_started = 0; conn_t0 = 0; }
                  if (streaming && !conn_t0) conn_t0 = now2;
                  if (!next_emit) next_emit = now2;

                  /* Bound pre-roll so a slow input cannot postpone the first
                   * frame indefinitely. */
                  if (jit_ms && qn > 0 && !jit_started && qn >= jit_tgt) {
                      jit_started = 1;
                      say("jit: pre-roll reached target "); say_int("", jit_tgt);
                      say(" AU(s) ~"); say_int("", (long)((iv_out ? iv_out : 40) * (u64)jit_tgt));
                      say(" ms, interval "); say_int("", (long)(iv_out ? iv_out : 40));
                      say(" ms\n");
                  }
                  if (!jit_ms) jit_started = 1;          /* --no-jit: legacy   */
                  if (now2 - lat_log_ms >= 2000 && lat_n) {
                      u64 tmp[64]; int k2, kk;
                      for (k2 = 0; k2 < (int)lat_n; k2++) tmp[k2] = lat_ring[k2];
                      for (k2 = 1; k2 < (int)lat_n; k2++) { u64 v = tmp[k2]; kk = k2 - 1;
                          while (kk >= 0 && tmp[kk] > v) { tmp[kk+1] = tmp[kk]; kk--; }
                          tmp[kk+1] = v; }
                      lat_log_ms = now2;
                      say("lat: ours p50="); say_int("", (long)tmp[lat_n/2]);
                      say(" p95="); say_int("", (long)tmp[(lat_n*95)/100]);
                      say(" max="); say_int("", (long)lat_max);
                      say(" ms  qn="); say_int("", (long)qn);
                      say(" tgt="); say_int("", jit_tgt);
                      say(" iv="); say_int("", (long)iv); say(" ms\n");
                  }
                  /* Compare arrival and emission percentiles over the same
                   * two-second window as sequence gaps, completed frames and
                   * pacing overruns. */
                  if (now2 - cad_win_ms >= 2000) {
                      u64 a50, a95, amx, e50, e95, emx;
                      u64 d_ov = m.spread_overruns - cad_prev_ov;
                      u64 d_sk = m.spread_skipped  - cad_prev_sk;
                      u64 d_df = m.deferred_arms   - cad_prev_df;
                      u64 d_in = g_au_in  - cad_prev_in;
                      u64 d_ot = g_au_out - cad_prev_out;
                      cad_pct(cad_arr, cad_arr_n, &a50, &a95, &amx);
                      cad_pct(cad_emi, cad_emi_n, &e50, &e95, &emx);
                      say("cad: arr p50="); say_num((long)a50);
                      say(" p95=");         say_num((long)a95);
                      say(" max=");         say_num((long)amx);
                      say(" | emi p50=");   say_num((long)e50);
                      say(" p95=");         say_num((long)e95);
                      say(" max=");         say_num((long)emx);
                      say(" | au=");        say_num((long)d_in);
                      say(" out=");         say_num((long)d_ot);
                      say(" seqgap=");      say_num((long)cad_seq_gaps);
                      say(" lost=");        say_num((long)cad_seq_lost);
                      say(" ovr=");         say_num((long)d_ov);
                      say(" skip=");        say_num((long)d_sk);
                      say(" defer=");       say_num((long)d_df);
                      say(" | qn=");        say_num((long)qn);
                      say(" tgt=");         say_num((long)jit_tgt);
                      say(" iv=");          say_num((long)(iv_out ? iv_out : 40));
                      say(" ms\n");
                      cad_prev_ov  = m.spread_overruns;
                      cad_prev_sk  = m.spread_skipped;
                      cad_prev_df  = m.deferred_arms;
                      cad_prev_in  = g_au_in;
                      cad_prev_out = g_au_out;
                      cad_win_ms   = now2;
                      cad_arr_i = cad_arr_n = 0;
                      cad_emi_i = cad_emi_n = 0;
                  }
                  if (jit_ms && !jit_started && conn_t0 &&
                      now2 - conn_t0 >= (u64)jit_ms) {
                      jit_started = 1;
                      say("jit: pre-roll TIMED OUT with "); say_int("", (long)qn);
                      say(" of "); say_int("", jit_tgt); say(" AU(s)\n");
                  }

                  if (streaming && jit_started && qn > 0 && now2 >= next_emit) {
                      /* Defer the next frame while the preceding access unit is
                       * still being paced. Arming it early would force an
                       * immediate drain. */
                      if (m.dndg) {
                          emit_pump(&m, now_ns());
                          if (m.dndg) {
                              m.deferred_arms++;
                              next_emit = now2 + (iv > 2 ? iv / 2 : 1);
                          }
                      }
                      if (!m.dndg) {
                          /* Catch up by shortening the interval while retaining
                           * datagram pacing. */
                          pc.iv_ms = !jit_ms ? 0
                                   : ((jit_tgt && qn > jit_tgt + 3)
                                          ? (iv > 2 ? iv / 2 : iv) : iv);
                          /* Measure queue residence time separately from
                           * encoder and network latency. */
                          { u64 l = now2 - qarr[qh];
                            lat_ring[lat_i & 63] = l;
                            lat_i++;
                            if (lat_i > 63) lat_n = 64; else if (lat_n < 64) lat_n++;
                            if (l > lat_max) lat_max = l; }
                          pace_emit(&pc, qb[qh], ql[qh], qidr[qh]);
                          pc.iv_ms = 0;
                          qh = (qh + 1) % QCAP;
                          qn--;
                          next_emit = now2 + iv;
                      }
                  } else if (streaming && jit_started && qn == 0 &&
                             now2 >= next_emit) {
                      /* Preserve the release phase on underrun and increase the
                       * target depth to absorb longer input gaps. */
                      underruns++;
                      starve_at = now2;
                      next_emit = now2 + iv;
                      if (now2 - last_grow > 500 && jit_tgt < jit_max) {
                          jit_tgt++;
                          last_grow = now2;
                          say("jit: grow -> "); say_int("", jit_tgt);
                          say(" AU(s) after a starved tick (total ");
                          say_int("", (long)underruns); say(")\n");
                      }
                  } else if (streaming && jit_started && jit_tgt > jit_min &&
                             now2 - starve_at > 4000 && now2 - last_shrink > 2000) {
                      /* Reduce buffering after a stable interval. */
                      jit_tgt--;
                      last_shrink = now2;
                      say("jit: shrink -> "); say_int("", jit_tgt);
                      say(" AU(s) after 4 s without starvation\n");
                  }

                  /* Drain excess depth at a shorter interval without disabling
                   * packet pacing. */
                  if (qn > QMAXDRAIN) {
                      pc.iv_ms = !jit_ms ? 0 : (iv > 2 ? iv / 2 : iv);
                      while (qn > QMAXDRAIN) {
                          pace_emit(&pc, qb[qh], ql[qh], qidr[qh]);
                          qh = (qh + 1) % QCAP;
                          qn--;
                          overflow_drains++;
                      }
                      pc.iv_ms = 0;
                  }
                }

                /* Service due datagrams before reading input, including the
                 * first packet of a newly scheduled access unit. */
                emit_pump(&m, now_ns());

                if (ready) {
                u8 hdr[MIB3_HELP_HDRLEN];
                /* AF_UNIX stream reads may split the 16-byte header at any byte
                 * boundary. */
                long r = 0; usize_t gh = 0;
                while (gh < MIB3_HELP_HDRLEN) {
                    r = read(uni, hdr + gh, MIB3_HELP_HDRLEN - gh);
                    if (r > 0) { gh += (usize_t)r; continue; }
                    break;
                }
                if (gh == 0 && r < 0) continue;   /* spurious poll wakeup: re-arm */
                if (gh != MIB3_HELP_HDRLEN) {     /* EOF, or short with no recovery */
                    if (gh) say("short header -- connection lost\n");
                    break;
                }
                u32 magic, len; u64 rseq;
                memcpy(&magic, hdr, 4); memcpy(&len, hdr + 4, 4); memcpy(&rseq, hdr + 8, 8);
                /* Record sequence gaps on the receiver-to-sender socket
                 * separately from RTP packet loss. */
                if (rseq) {
                    if (cad_seq_last && rseq > cad_seq_last + 1) {
                        cad_seq_gaps++;
                        cad_seq_lost += rseq - cad_seq_last - 1;
                    }
                    cad_seq_last = rseq;
                }
                if (magic != MIB3_HELP_MAGIC || len > MIB3_HELP_MAXLEN) { say("bad helper frame\n"); break; }
                if ((usize_t)len > ucap) {
                    u8 *nb = (u8 *)realloc(uo, len);
                    if (!nb) { say("oom\n"); break; }
                    uo = nb; ucap = len;
                }
                usize_t got = 0;
                while (got < (usize_t)len) {
                    long rr = read(uni, uo + got, (usize_t)len - got);
                    if (rr <= 0) break;
                    got += (usize_t)rr;
                }
                if (got != (usize_t)len) { say("short payload -- connection lost\n"); break; }

                /* Fold a VCL-free record into the next frame (see the block above). */
                if (!nofold) {
                    int ch = 0;
                    if (cfg_absorb(&cfg, uo, (usize_t)len, &ch)) {
                        if (ch) hdr_pending = 1;   /* a real header change rides the next AU */
                        continue;
                    }
                }

                /* arrival-gap accounting: this is the evidence the pacer acts on */
                u64 nar = now_ms();
                if (last_arrive && nar - last_arrive > 250) gaps++;
                /* Exclude long pauses from the frame interval distribution. */
                if (last_arrive) {
                    u64 d = nar - last_arrive;
                    if (d <= 1000) cad_push(cad_arr, &cad_arr_i, &cad_arr_n, d);
                }
                last_arrive = nar;

                /* Count input before the binding check so the supervisor can
                 * detect a live stream in monitor mode. */
                g_au_in++;
                if (m.out_fd < 0) {
                    /* Keep codec configuration but do not queue stale frames
                     * while unbound. */
                    state_maybe(0);
                    continue;
                }

                /* START GATE: hold until params + an IDR are both in hand. */
                /* Only picture records contribute to the frame rate.
                 * Configuration records share the input socket but have no
                 * presentation time. */
                if (!rt_t0) rt_t0 = nar;
                rt_n++;
                int idr = au_has_idr(uo, (usize_t)len);
                usize_t cl = !nofold && (hdr_pending || idr) ? cfg.len : 0;
                usize_t tot = cl + (usize_t)len;
                if (!noidr && !streaming && !idr) {
                    if ((held++ & 0x3f) == 0) {
                        say("gate: waiting for a decodable start (IDR); held ");
                        say_int("", (long)held);
                    }
                    continue;
                }
                /* Emit on a schedule instead of immediately (see the pacer block). */
                if (qn == QCAP) {                  /* queue full: bound the latency */
                    pace_emit(&pc, qb[qh], ql[qh], qidr[qh]);
                    qh = (qh + 1) % QCAP;
                    qn--;
                }
                int qi = (qh + qn) % QCAP;
                if (tot > qcap[qi]) {
                    u8 *nb = (u8 *)realloc(qb[qi], tot);
                    if (!nb) { say("oom\n"); break; }
                    qb[qi] = nb; qcap[qi] = tot;
                }
                if (cl) memcpy(qb[qi], cfg.b, cl);
                memcpy(qb[qi] + cl, uo, (usize_t)len);
                if (!streaming) {
                    if (!noidr && !nofold && !decodable_start(qb[qi], tot)) {
                        held++;
                        continue;
                    }
                    streaming = 1;
                    say("gate: IDR in hand after "); say_int("", (long)held);
                    say(" held AU(s) -- starting the stream\n");
                }
                hdr_pending = 0;
                qidr[qi] = idr;
                ql[qi] = tot; qarr[qi] = nar; qn++;

                /* pending bytes on the socket are the real backlog signal */
                if (!noidr && qn > 3) {
                    long pend = pending_bytes(uni);
                    if (pend > (long)MAX_PENDING) {
                        /* Account for all discarded frames before resetting the
                         * queue and waiting for a fresh IDR. */
                        backlog_aus += (u64)qn;
                        qh = 0; qn = 0;
                        streaming = 0;
                        m.au_opens_gate = 0;  /* a pre-reset AU cannot re-arm readiness */
                        g_ready = 0; state_maybe(1);
                        backlog++;
                        say("gate: backlog "); say_int("", pend);
                        say(" bytes -- drained "); say_int("", (long)backlog_aus);
                        say(" AUs forward to the next IDR\n");
                    }
                }
                }   /* end: a record was ready */

            }
            frame = pc.frame;
            close(uni);
            /* EOF invalidates both the in-flight picture and the jitter queue.
             * Never flush old navigation onto a released or re-acquired port. */
            m.dndg = m.dcursor = 0;
            m.au_iv_ms = 0;
            conn_state(0);
            say("conn close frame="); say_int("", (long)frame);
            say("  arrival-gaps>250ms="); say_int("", (long)gaps);
            /* Separate queue starvation and depth correction from packet pacing
             * overruns. */
            say("  jit: starved-ticks="); say_int("", (long)underruns);
            say("  depth-drains="); say_int("", (long)overflow_drains);
            say("  spread-overruns="); say_int("", (long)m.spread_overruns);
            say("  spread-skipped="); say_int("", (long)m.spread_skipped);
            say("  deferred-arms="); say_int("", (long)m.deferred_arms);
            if (m.pace_oom) { say("  PACE-OOM="); say_int("", (long)m.pace_oom); }
            say("\n");
            { int k2; for (k2 = 0; k2 < QCAP; k2++) { free(qb[k2]); } }
            if (held || backlog) {
                say("  gate: held=");   say_int("", (long)held);
                say("  backlog drains="); say_int("", (long)backlog);
                say("  backlog AUs discarded="); say_int("", (long)backlog_aus);
                say("  streaming=");    say_int("", (long)streaming);
            }
        }
    }
    emit_drain(&m, 0);
    mux_flush(&m);
    say("datagrams: "); say_int("", m.seq);
    { u64 el = now_ms() - m.t0_ms;
      say("elapsed_ms: "); say_int("", (long)el);
      say("write-failures: "); say_int("", (long)m.wfail);
      if (el > 0) { say("datagrams/sec: "); say_int("", (long)((m.seq * 1000ull) / el)); }
    }
    if (ls >= 0) close(ls);
    close(m.out_fd);
    return 0;
}

#if defined(MIB3_UNIT_AARCH64)
/* Read argc and argv from the initial AArch64 stack before a compiler-generated
 * prologue can change SP. */
__asm__(
    ".text\n"
    ".global _start\n"
    "_start:\n"
    "  mov x9, sp\n"       /* x9 = &argc (kernel stack) */
    "  ldr w0, [x9]\n"     /* argc */
    "  add x1, x9, #8\n"   /* argv */
    "  bl  mib3_run\n"
    "  bl  _exit\n"        /* w0 = return */
    "  b   .\n");
#endif

#if !defined(MIB3_UNIT_AARCH64)
int main(int argc, char **argv) { return mib3_run(argc, argv); }
#endif
