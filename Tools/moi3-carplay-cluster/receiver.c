/* LG MOI3 secondary display receiver. Adapted from aslaniar/mib3-carplay-cluster
 * (942df81) and the MU1940 AltScreen port. Only the three display entry points
 * are interposed. Always call the factory main-screen implementation; send
 * compressed cluster access units to the out-of-process RTP sender. */
#include "carplay.h"

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long      u64;
typedef long               s64;
static u64 mono_ms(void);          /* defined below; used by the lossless AU hop */
typedef long               ssize_t_;

/* CF types (opaque) */
typedef const void        *CFTypeRef;
typedef const void        *CFStringRef;
typedef const void        *CFArrayRef;
typedef void              *CFMutableArrayRef;
typedef const void        *CFDictionaryRef;
typedef void              *CFMutableDictionaryRef;
typedef const void        *CFAllocatorRef;
typedef long               CFIndex;
typedef unsigned char      Boolean;
typedef unsigned int       CFStringEncoding;

#define ULL unsigned long long

/* ---- libc + ld, resolved at runtime (declared here, no headers) ---------- */
extern void  *dlsym(void *handle, const char *name);
extern char  *getenv(const char *name);
extern int    open(const char *path, int flags, ...);
extern long   write(int fd, const void *buf, unsigned long n);
extern int    close(int fd);
extern void  *memset(void *dst, int c, unsigned long n);
extern void  *memcpy(void *dst, const void *src, unsigned long n);
extern int    strcmp(const char *a, const char *b);
extern int    strncmp(const char *a, const char *b, unsigned long n);

#define RTLD_NEXT    ((void *)-1L)
#define RTLD_DEFAULT ((void *)0)

extern void *dlsym(void *handle, const char *name);
static void *R(const char *name)
{
  void *p = dlsym(RTLD_NEXT, name);
  if (!p) p = dlsym(RTLD_DEFAULT, name);
  return p;
}

#define O_WRONLY 1
#define O_CREAT  0100
#define O_APPEND 02000

/* ---- minimal string/format helpers (no libc stdio) ----------------------- */

typedef struct { char *p; unsigned long cap, n; } buf;
/* NB: n must never exceed cap, or logline()'s write(fd,mem,n) would read past
 * the fixed stack buffer.  Saturate (drop overlong tails) instead of counting
 * bytes we did not store.  Callers NUL-terminate explicitly after building. */
static void bch(buf *b, char c){ if (b->n < b->cap){ b->p[b->n]=c; b->n++; } }
static void bs(buf *b, const char *s){ unsigned long i=0; while(s && s[i]) bch(b,s[i++]); }
static void bu64(buf *b, u64 v, int base, int minw){
  char t[24]; int k=0; if(v==0) t[k++]='0';
  const char *hx="0123456789abcdef";
  while (v){ t[k++]=hx[v%base]; v/=base; }
  while (k<minw) t[k++]='0';
  while (k--) bch(b, t[k]);
}
static void bhex(buf *b, u64 v){ bs(b,"0x"); bu64(b,v,16,0); }

/* ---- logging ------------------------------------------------------------- */
static void logline(const char *tag, const char *msg){
  char mem[2048]; buf b = { mem, sizeof(mem)-2, 0 };
  bs(&b,"[CarPlay] "); bs(&b,tag); bs(&b,": "); bs(&b,msg); bch(&b,'\n');
  mem[b.n]=0;                       /* b.n <= cap = sizeof-2 -> always in-bounds */
  static unsigned long logged;
  if (__atomic_fetch_add(&logged,b.n,__ATOMIC_RELAXED) < 64*1024) write(2, mem, b.n);
}

static void logkv(const char *tag, const char *key, u64 v, int hex){
  if (hex) return; /* Do not put process addresses in the journal. */
  char mem[256]; buf b={mem,sizeof(mem)-2,0};
  bs(&b,key); bs(&b,"="); if(hex) bhex(&b,v); else bu64(&b,v,10,0);
  mem[b.n]=0;
  logline(tag, mem);
}

extern int socket(int, int, int);
extern int connect(int, const void*, unsigned int);
extern int setsockopt(int, int, int, const void*, unsigned int);
extern int getsockopt(int, int, int, void *, unsigned int *);
extern long send(int, const void*, unsigned long, int);
extern long recv(int, void*, unsigned long, int);
extern int *__errno_location(void);
extern long time(long *);
static u64 env_num(const char *name, u64 dflt); /* defined after the CF section */
#define SHIM_ERRNO (*__errno_location())
#define O_NONBLOCK_ 04000
#define SOL_SOCKET_ 1
#define SO_SNDTIMEO_ 21
#define SO_SNDBUF_  7
static int hlp_fd = -1;
static unsigned long hlp_seq = 0, hlp_sent = 0, hlp_drop = 0, hlp_conns = 0;
/* the granted SO_SNDBUF of the live helper socket (0 = unknown).  The send-side
 * buffer is what decides whether a decoder that pauses ~100 ms turns into a
 * dropped AU, and it is the one hop with no other counter. */
static int hlp_sndbuf = 0;

static int  hlp_eagain = 0;          /* consecutive EAGAINs since the last success */
static u64  hlp_last_ok_ms = 0;      /* mono_ms() of the last fully-sent record */
static long hlp_wait_ms(void){       /* the shared per-record WAIT budget */
  static long cached = -1;
  if (cached < 0){ cached = (long)env_num("MIB3_SHIM_HLP_WAIT", 60); if (cached < 0) cached = 0; }
  return cached;
}
static long hlp_stall_ms(void){      /* ms-resolution dead-consumer cap */
  static long cached = -1;
  if (cached < 0){ cached = (long)env_num("MIB3_SHIM_HLP_STALL_MS", 600); if (cached < 0) cached = 0; }
  return cached;
}
static void helper_close(void){
  if (hlp_fd >= 0){ close(hlp_fd); hlp_fd = -1; }
  hlp_eagain = 0;                    /* a fresh socket starts with a clean slate */
  hlp_sndbuf = 0;
}
static const char *helper_path(void){
  return MIB3_HELP_SOCK_DEFAULT;
}

static int helper_connect(void);          /* forward: the pump hands the attempt to it */
static void helper_reattach_pump(void)
{
  static long last_try = -1;
  long now = time(0);
  if (hlp_fd >= 0) return;
  if (now == last_try) return;
  last_try = now;
  (void)helper_connect();
}
static int helper_connect(void){
  struct { unsigned short fam; char path[108]; } sa;
  int fd, i;
  if (hlp_fd >= 0) return 0;
  { const char *p = helper_path();
    memset(sa.path, 0, 108);
    for (i = 0; i < 107 && p[i]; i++) sa.path[i] = p[i]; }
  sa.fam = 1 /*AF_UNIX*/;
  fd = socket(1 /*AF_UNIX*/, 1 /*SOCK_STREAM*/, 0);
  if (fd < 0){ logkv("sink","helper socket() errno",(u64)(unsigned)SHIM_ERRNO,0); return -1; }
  if (connect(fd, &sa, sizeof(sa)) != 0){
    logline("sink/helper-path", helper_path());
    logkv("sink","helper connect() errno",(u64)(unsigned)SHIM_ERRNO,0);
    close(fd); return -1;
  }
  { struct { long s; long us; } tv; tv.s = 0; tv.us = 200000;
    setsockopt(fd, SOL_SOCKET_, SO_SNDTIMEO_, &tv, sizeof(tv)); }

  { long want = (long)env_num("MIB3_SHIM_HLP_SNDBUF", (u64)(4u<<20));
    if (want > 0){
      int sb = (int)(want > (64u<<20) ? (64u<<20) : want);
      setsockopt(fd, SOL_SOCKET_, SO_SNDBUF_, &sb, sizeof(sb));
    }
    { int got = 0; unsigned int gl = (unsigned int)sizeof(got);
      if (getsockopt(fd, SOL_SOCKET_, SO_SNDBUF_, &got, &gl) == 0){
        hlp_sndbuf = got;
        logkv("sink","helper sndbuf granted",(u64)(u32)got,0);
        if (got < 425984) /* 2*208KB: the pre-bring_up ceiling */
          logline("sink","helper sndbuf CLAMPED -- raise net.core.wmem_max (bring_up.sh does it) or AUs will drop here");
      } }
  }
  hlp_fd = fd; hlp_conns++;
  logkv("sink","helper connect #",(u64)hlp_conns,0);
  return 0;
}

#define MIB3_MSG_NOSIGNAL 0x4000

#define MIB3_MSG_DONTWAIT 0x40

/* (time() and env_num() are declared at the top of the sink block.) */

static void hlp_drop_log(const char *why){
  static long last_log = 0;
  long now = time(0);
  if (now == last_log) return;
  last_log = now;
  logline("sink/drop/why", why ? why : "?");
  logkv("sink","helper dropped total",(u64)hlp_drop,0);
  logkv("sink","helper sent total",(u64)hlp_sent,0);
  logkv("sink","helper sndbuf",(u64)(u32)hlp_sndbuf,0);
}

static long send_all(int fd, const void *p, unsigned long n, int wait_ms)
{
  const unsigned char *b = (const unsigned char *)p;
  unsigned long off = 0;
  u64 deadline = mono_ms() + (u64)(wait_ms > 0 ? wait_ms : 0);
  int spins = 0;
  /* ITERATION BOUND: the wall clock is the primary bound, but a process with NO
   * clock at all (mono_ms()==0 forever -- the trap that hung the audit bench's
   * hostile-peer run) would never expire the deadline.  Cap the EAGAIN wait at
   * 100 iterations x 20 ms = 2 s hard, independent of the clock, so the receiver
   * thread can never spin forever on this hop. */
  while (off < n){
    long r = send(fd, b + off, n - off, MIB3_MSG_NOSIGNAL|MIB3_MSG_DONTWAIT);
    if (r > 0){ off += (unsigned long)r; continue; }
    if (r < 0 && SHIM_ERRNO == 4 /*EINTR*/){
      /* A signal through carplay is routine; it interrupts nothing.  The old
       * code fell through to the fatal path below and helper_close()d for it --
       * a socket churn on every stray signal. */
      continue;
    }
    if (r < 0 && SHIM_ERRNO == 11 /*EAGAIN*/){
      struct pollfd { int fd; short ev; short rev; } pf;
      extern int poll(void*, unsigned long, int);
      if (mono_ms() >= deadline) return -1;
      if (++spins > 100) return -1;            /* clock-less belt: ~2 s hard cap */
      pf.fd = fd; pf.ev = 4 /*POLLOUT*/; pf.rev = 0;
      poll(&pf, 1, 20);
      continue;
    }
    return -1;
  }
  return (long)n;
}

static int helper_feed(const void *data, unsigned long len, unsigned long ts){
  unsigned char hdr[MIB3_HELP_HDRLEN];
  u32 m32; u64 m64; int i;
  (void)ts;
  if (!data || !len || len > MIB3_HELP_MAXLEN) return -1;
  if (hlp_fd < 0){
    /* With no decoder attached, every AU would otherwise attempt connect()
     * (~100/s, measured as syscall churn).  One attempt per second is plenty:
     * the socket appears once the decoder starts. */
    static long last_try = 0;
    extern long time(long *);
    long now = time(0);
    if (now != last_try){
      last_try = now;
      if (helper_connect() != 0){ hlp_drop++; hlp_drop_log("no decoder attached (helper absent)"); return -1; }
    } else { hlp_drop++; hlp_drop_log("no decoder attached (1/s connect gate)"); return -1; }
  }
  m32 = MIB3_HELP_MAGIC; for (i=0;i<4;i++) hdr[i]   = (unsigned char)((m32 >> (i*8)) & 0xff);
  m32 = (u32)len;        for (i=0;i<4;i++) hdr[4+i] = (unsigned char)((m32 >> (i*8)) & 0xff);
  m64 = ++hlp_seq;       for (i=0;i<8;i++) hdr[8+i] = (unsigned char)((m64 >> (i*8)) & 0xff);
  { long r = send_all(hlp_fd, hdr, MIB3_HELP_HDRLEN, hlp_wait_ms());
    if (r != (long)MIB3_HELP_HDRLEN){
      hlp_drop++;

      if (r < 0 && SHIM_ERRNO == 11 /*EAGAIN*/){
        u64 now2 = mono_ms();
        long emax = (long)env_num("MIB3_SHIM_HLP_EAGAIN", 32);
        hlp_eagain++;
        hlp_drop_log("hdr send EAGAIN (decoder not reading / sndbuf full)");
        if (hlp_eagain >= emax ||
            (hlp_last_ok_ms && now2 - hlp_last_ok_ms > (u64)hlp_stall_ms())){
          logkv("sink","helper EAGAIN bound tripped -- closing",(u64)(u32)hlp_eagain,0);
          helper_close();
        }
      } else {
        hlp_drop_log("hdr send failed (fatal errno / partial)");
        helper_close();
      }
      return -1; }
  }
  { long r = send_all(hlp_fd, data, len, hlp_wait_ms());
    if (r != (long)len){
      /* Partial record = permanent desync; the helper must reconnect. */
      hlp_drop++; helper_close(); hlp_drop_log("body send short/partial (desync)"); return -1; } }
  hlp_eagain = 0;                 /* a complete record went out: reset the bound */
  hlp_last_ok_ms = mono_ms();
  hlp_sent++;
  return 0;
}

/* ---- CF/libAirPlay symbols, lazily resolved ------------------------------ */
typedef CFStringRef (*fn_CFStringCreateWithCString)(CFAllocatorRef,const char*,CFStringEncoding);
typedef Boolean     (*fn_CFStringGetCString)(CFStringRef,char*,CFIndex,CFStringEncoding);
typedef CFIndex     (*fn_CFArrayGetCount)(CFArrayRef);
typedef CFTypeRef   (*fn_CFArrayGetValueAtIndex)(CFArrayRef,CFIndex);
typedef CFMutableArrayRef (*fn_CFArrayCreateMutable)(CFAllocatorRef,CFIndex,const void*);
typedef void        (*fn_CFArrayAppendValue)(CFMutableArrayRef,const void*);
/* CFArrayAppendInt64(dict, s64) -- exported by the unit's libCoreUtils CFLite
 * (verified: llvm-readelf on lge/app_rw/lib64/libCoreUtils.so).  Needed for
 * adjacentViewAreas = [0] in updateViewArea (see the VIEW AREAS block). */
typedef void        (*fn_CFArrayAppendInt64)(CFMutableArrayRef,s64);
typedef void        (*fn_CFDictionarySetValue)(CFMutableDictionaryRef,const void*,const void*);
typedef CFTypeRef   (*fn_CFDictionaryGetValue)(CFDictionaryRef,const void*);
typedef void        (*fn_CFShow)(CFTypeRef);
typedef void        (*fn_CFRelease)(CFTypeRef);
typedef void        (*fn_CFDictionarySetInt64)(CFMutableDictionaryRef,const void*,s64);
typedef CFMutableDictionaryRef (*fn_CFDictionaryCreateMutable)(CFAllocatorRef,CFIndex,const void*,const void*);
typedef CFMutableDictionaryRef (*fn_CFDictionaryCreateMutableCopy)(CFAllocatorRef,CFIndex,CFDictionaryRef);
typedef s64         (*fn_CFDictionaryGetInt64)(CFDictionaryRef,const void*,s64);
typedef unsigned long (*fn_CFGetTypeID)(CFTypeRef);
typedef unsigned long (*fn_CFTypeGetTypeID)(void);
/* for the value dumper */
typedef CFIndex     (*fn_CFDictionaryGetCount)(CFDictionaryRef);
typedef CFArrayRef  (*fn_CFDictionaryCopyKeys)(CFAllocatorRef,CFDictionaryRef);
typedef long long   (*fn_CFGetInt64)(CFTypeRef,int*);

/* --- cluster-stream (type 111) path: exported unit helpers the shim reuses --- */
typedef int  (*fn_ServerSocketOpen)(unsigned, int, int, int, int*, int, int*);
typedef int  (*fn_NetSocketCreate)(void**, int);
typedef int  (*fn_NetSocketNative)(void*);
typedef int  (*fn_SocketAccept)(int, unsigned long, int*, void*);
typedef void (*fn_SocketSetQoS)(int, int);
typedef int  (*fn_ScreenCreate)(void**);
typedef int  (*fn_ScreenSetup)(void*, void*);
typedef int  (*fn_ScreenStart)(void*, void*);
typedef int  (*fn_ScreenStop)(void*);
typedef void (*fn_ScreenDelete)(void*);   /* frees the screen (free()) -- StopSession does NOT */
typedef int  (*fn_ScreenProcFrames)(void*, void*, int);
typedef int  (*fn_ScreenSetSec)(void*, void*, void*);
typedef int  (*fn_ScreenSetChaCha)(void*, void*, s64);
typedef void (*fn_ScreenSetTS)(void*, void*);
typedef int  (*fn_DeriveAES)(void*, int, s64, void*, void*);
typedef int  (*fn_pthreadCreate)(void**, const void*, void*(*)(void*), void*);
typedef int  (*fn_close)(int);
typedef int  (*fn_chachaDerive)(void*, s64, int, int, void*); /* returns int status (0=ok) */

typedef void (*fn_cx_init)(void*, const void*, const void*);      /* ctx,key,nonce8 */
typedef void (*fn_cx_aad)(void*, const void*, unsigned long);       /* ctx,aad,len  */
typedef long (*fn_cx_dec)(void*, const void*, long, void*);        /* ctx,src,len,dst -> plainlen */
typedef long (*fn_cx_ver)(void*, const void*, const void*, int*);   /* ctx,tag_computed,tag_wire,&ok -> taglen */
typedef int  (*fn_ctr_init)(void*, const void*, const void*);     /* AES_CTR_Init(ctx,key,iv) */
typedef int  (*fn_ctr_upd)(void*, const void*, long, void*);      /* AES_CTR_Update(ctx,src,len,dst) */

/* NB: the 7 numeric args are 32-bit (undefined4 in the plugin) -- match the ABI. */
typedef int (*fn_AddScreenDisplay)(CFMutableArrayRef*, CFStringRef,
                                   int, int, int, int, int, int, int);
typedef int  (*fn_SessionSetup)(void*, void*, void**, int);   /* real ABI: returns the setup status, 4 args */

typedef int  (*fn_SendCommand)(void*, void*, void*, void*);

typedef void *(*fn_CopyServerInfo)(void*, void*, void*);

static fn_CFStringCreateWithCString p_CFStringCreateWithCString;
static fn_CFStringGetCString        p_CFStringGetCString;
static fn_CFArrayGetCount           p_CFArrayGetCount;
static fn_CFArrayGetValueAtIndex    p_CFArrayGetValueAtIndex;
static fn_CFArrayAppendValue        p_CFArrayAppendValue;
static fn_CFArrayAppendInt64        p_CFArrayAppendInt64;
static fn_CFDictionarySetValue      p_CFDictionarySetValue;
static fn_CFDictionaryGetValue      p_CFDictionaryGetValue;
static fn_CFShow                    p_CFShow;
static fn_CFRelease                 p_CFRelease;
static fn_CFDictionarySetInt64      p_CFDictionarySetInt64;
static fn_CFDictionaryCreateMutable p_CFDictionaryCreateMutable;
static fn_CFDictionaryCreateMutableCopy p_CFDictionaryCreateMutableCopy;
static fn_CFDictionaryGetInt64      p_CFDictionaryGetInt64;
static fn_CFGetTypeID               p_CFGetTypeID;
static fn_CFTypeGetTypeID           p_CFArrayGetTypeID;
static fn_CFTypeGetTypeID           p_CFDictionaryGetTypeID;
static fn_CFTypeGetTypeID           p_CFStringGetTypeID;
static fn_CFTypeGetTypeID           p_CFNumberGetTypeID;
static fn_CFTypeGetTypeID           p_CFBooleanGetTypeID;
static fn_CFDictionaryGetCount      p_CFDictionaryGetCount;
static fn_CFGetInt64                p_CFGetInt64;
static void *p_kCFTypeArrayCallBacks;
static void *p_kCFLDictKeyCB;
static void *p_kCFLDictValCB;
static void *p_kCFLBooleanTrue;
static void *p_kCFLBooleanFalse;

/* cluster-stream (type 111) helpers + libAirPlay base (for RVA calls) */
static fn_DeriveAES         p_DeriveAES;
static fn_cx_init           p_cx_init;
static fn_cx_aad            p_cx_aad;
static fn_cx_dec            p_cx_dec;
static fn_cx_ver            p_cx_ver;
static fn_ctr_init          p_ctr_init;
static fn_ctr_upd           p_ctr_upd;
static fn_pthreadCreate     p_pthreadCreate;
static fn_close             p_close;
typedef long (*fn_syscall)(long, ...);
static fn_syscall           p_syscall;
static long (*p_clock_gettime)(int, void*);
static void *(*p_malloc)(unsigned long);
static void  (*p_free)(void*);
static char                *g_libap_base = 0;

static fn_AddScreenDisplay real_AddScreenDisplay;
static fn_SessionSetup     real_SessionSetup;
static fn_CopyServerInfo   real_CopyServerInfo;
static fn_SendCommand      p_SendCommand;    /* the stock command shipper (showUI/forceKeyFrame/setNightMode) */

static int resolved = 0;

static volatile int g_cluster_advertised = 0;
static volatile int g_info_completed = 0;   /* set when the /info seam completed a cluster advert */

/* the cluster uuid we advertised (same string goes into /info and into the
 * showUI/forceKeyFrame/setNightMode command params -- CarKit matches it) */
static char g_cluster_uuid_str[64];
static volatile long g_night_mode = 0;     /* the advertised nightMode (for setNightMode) */

static volatile long g_night_applied = -2;  /* the mode last sent to the phone */
/* session that owns the live cluster stream (command target for showUI etc.) */
static void *volatile g_cmd_session = 0;

static volatile unsigned g_cmd_gen = 0;
/* The view-area index we believe the PHONE has applied, and the index we last
 * REQUESTED.  g_va_current moves only on a status-0 completion (never on send),
 * so a refused switch cannot strand the display in a state we think we are in. */
static volatile int g_va_current = 0;

#define CLUSTER_URL_DEFAULT "maps:/car/instrumentcluster/map"
static struct cp_display display;
#define g_cluster_url display.url
#define K128 (0x08000100)   /* kCFStringEncodingUTF8 */

static void resolve(void){
  if (resolved) return;
  resolved = 1;
  p_CFStringCreateWithCString = (fn_CFStringCreateWithCString)R("CFStringCreateWithCString");
  p_CFStringGetCString        = (fn_CFStringGetCString)       R("CFStringGetCString");
  p_CFArrayGetCount           = (fn_CFArrayGetCount)          R("CFArrayGetCount");
  p_CFArrayGetValueAtIndex    = (fn_CFArrayGetValueAtIndex)   R("CFArrayGetValueAtIndex");
  p_CFArrayAppendValue        = (fn_CFArrayAppendValue)       R("CFArrayAppendValue");
  p_CFArrayAppendInt64        = (fn_CFArrayAppendInt64)       R("CFArrayAppendInt64");
  p_CFDictionarySetValue      = (fn_CFDictionarySetValue)     R("CFDictionarySetValue");
  p_CFDictionaryGetValue      = (fn_CFDictionaryGetValue)     R("CFDictionaryGetValue");
  p_CFShow                    = (fn_CFShow)                   R("CFShow");
  p_CFRelease                 = (fn_CFRelease)                R("CFRelease");
  p_CFDictionarySetInt64      = (fn_CFDictionarySetInt64)     R("CFDictionarySetInt64");
  p_CFDictionaryCreateMutable = (fn_CFDictionaryCreateMutable)R("CFDictionaryCreateMutable");
  p_CFDictionaryCreateMutableCopy = (fn_CFDictionaryCreateMutableCopy)R("CFDictionaryCreateMutableCopy");
  p_CFDictionaryGetInt64      = (fn_CFDictionaryGetInt64)     R("CFDictionaryGetInt64");
  p_CFGetTypeID               = (fn_CFGetTypeID)              R("CFGetTypeID");
  p_CFArrayGetTypeID          = (fn_CFTypeGetTypeID)          R("CFArrayGetTypeID");
  p_CFDictionaryGetTypeID     = (fn_CFTypeGetTypeID)          R("CFDictionaryGetTypeID");
  p_CFStringGetTypeID         = (fn_CFTypeGetTypeID)          R("CFStringGetTypeID");
  p_CFNumberGetTypeID         = (fn_CFTypeGetTypeID)          R("CFNumberGetTypeID");
  p_CFBooleanGetTypeID        = (fn_CFTypeGetTypeID)          R("CFBooleanGetTypeID");
  p_CFDictionaryGetCount      = (fn_CFDictionaryGetCount)     R("CFDictionaryGetCount");
  p_CFGetInt64                = (fn_CFGetInt64)               R("CFGetInt64");
  /* cluster-stream helpers (libAirPlay / libCoreUtils exports) */
  p_DeriveAES         = (fn_DeriveAES)        R("AirPlay_DeriveAESKeySHA512ForScreen");
  p_cx_init           = (fn_cx_init)          R("chacha20_poly1305_init_64x64");
  p_cx_aad            = (fn_cx_aad)           R("chacha20_poly1305_add_aad");
  p_cx_dec            = (fn_cx_dec)           R("chacha20_poly1305_decrypt");
  p_cx_ver            = (fn_cx_ver)           R("chacha20_poly1305_verify");
  p_ctr_init          = (fn_ctr_init)         R("AES_CTR_Init");
  p_ctr_upd           = (fn_ctr_upd)          R("AES_CTR_Update");
  p_pthreadCreate     = (fn_pthreadCreate)    R("pthread_create");
  p_close             = (fn_close)            R("close");
  p_malloc            = (void*(*)(unsigned long)) R("malloc");
  p_free              = (void(*)(void*))          R("free");
  p_syscall           = (long(*)(long,...))       R("syscall");
  p_clock_gettime     = (long(*)(int,void*))      R("clock_gettime");
  /* the callbacks structs are data: dlsym returns their addresses.
   * NB: the unit's CoreFoundation Lite exports kCFL* callbacks -- the Apple
   * kCFTypeArrayCallBacks name does NOT exist here (that was a bug). */
  p_kCFTypeArrayCallBacks     = (void*)                        R("kCFLArrayCallBacksCFLTypes");
  p_kCFLDictKeyCB             = (void*)                        R("kCFLDictionaryKeyCallBacksCFLTypes");
  p_kCFLDictValCB             = (void*)                        R("kCFLDictionaryValueCallBacksCFLTypes");
  p_kCFLBooleanTrue           = (void*)                        R("kCFLBooleanTrue");
  p_kCFLBooleanFalse          = (void*)                        R("kCFLBooleanFalse");
  real_AddScreenDisplay       = (fn_AddScreenDisplay)          R("AirPlayInfoArrayAddScreenDisplay");
  real_SessionSetup           = (fn_SessionSetup)              R("AirPlayReceiverSessionSetup");
  real_CopyServerInfo         = (fn_CopyServerInfo)            R("AirPlayCopyServerInfo");
  p_SendCommand               = (fn_SendCommand)               R("AirPlayReceiverSessionSendCommand");


  if (real_AddScreenDisplay) g_libap_base = (char*)real_AddScreenDisplay - 0x1f670;

  logline("init","resolved");
  logkv("init","p_CFArrayAppendValue",(u64)p_CFArrayAppendValue,1);
  logkv("init","p_kCFTypeArrayCallBacks",(u64)p_kCFTypeArrayCallBacks,1);
  logkv("init","p_CFDictionarySetInt64",(u64)p_CFDictionarySetInt64,1);
  logkv("init","p_CFDictionaryCreateMutable",(u64)p_CFDictionaryCreateMutable,1);
  logkv("init","real_AddScreenDisplay",(u64)real_AddScreenDisplay,1);
  logkv("init","real_SessionSetup",(u64)real_SessionSetup,1);
  logkv("init","real_CopyServerInfo",(u64)real_CopyServerInfo,1);
  logkv("init","p_SendCommand",(u64)p_SendCommand,1);
}

static int env_on(const char *name, int dflt){
  char *v = getenv(name);
  if(!v || !v[0]) return dflt;
  return (v[0]=='1' || v[0]=='y' || v[0]=='Y' || v[0]=='t' || v[0]=='T');
}
static u64 env_num(const char *name, u64 dflt){
  char *v = getenv(name); if(!v) return dflt;
  u64 r=0; int any=0; while(*v>='0'&&*v<='9'){ r=r*10+(*v-'0'); v++; any=1; }
  return any?r:dflt;
}

extern long read(int,void*,unsigned long);
extern int access(const char *,int);
static int gate_active(void){return access(CP_DISPLAY,0)==0;}

/* Snapshot a whole session profile, never half an updated scene. Replacing
 * the file between connections cannot change the negotiated geometry. */
static int load_display(void){
  struct cp_display next;
  int fd=open(CP_DISPLAY,0);
  if(fd<0)return 0;
  long n=read(fd,&next,sizeof(next));
  close(fd);
  if(n!=sizeof(next) || next.area<0 || next.area>CP_CUSTOM ||
     next.width<1 || next.width>1280 || next.height<1 || next.height>480 ||
     next.left<0 || next.left>1280-next.width || next.top<0 || next.top>480-next.height ||
     next.url[sizeof(next.url)-1] || strncmp(next.url,"maps:/car/instrumentcluster",27)) return 0;
  display=next;
  return 1;
}
static void log_uuid(const char *tag, CFStringRef s){
  char tmp[128]; tmp[0]=0;
  if (s && p_CFStringGetCString && p_CFStringGetCString(s,tmp,sizeof(tmp),K128))
    logline(tag,tmp);
  else
    logkv(tag,"uuid(ptr)",(u64)s,1);
}

static CFMutableDictionaryRef last_dict(CFMutableArrayRef *inArray){
  if (!inArray || !*inArray || !p_CFArrayGetCount || !p_CFArrayGetValueAtIndex) return 0;
  CFIndex n = p_CFArrayGetCount(*inArray);
  if (n < 1) return 0;
  return (CFMutableDictionaryRef)p_CFArrayGetValueAtIndex(*inArray, n-1);
}
static CFStringRef sstr(const char *s){ return p_CFStringCreateWithCString ? p_CFStringCreateWithCString(0,s,K128) : 0; }

static void dseti(CFMutableDictionaryRef d, const char *key, s64 v){
  if (!d || !p_CFDictionarySetInt64) return;
  CFStringRef k = sstr(key);
  if (k){ p_CFDictionarySetInt64(d, k, v); if (p_CFRelease) p_CFRelease(k); }
}
static void dsetv(CFMutableDictionaryRef d, const char *key, const char *val){
  if (!d || !p_CFDictionarySetValue) return;
  CFStringRef k = sstr(key), v = sstr(val);
  if (k && v) p_CFDictionarySetValue(d, k, v);
  if (p_CFRelease){ if (v) p_CFRelease(v); if (k) p_CFRelease(k); }
}
static void dseto(CFMutableDictionaryRef d, const char *key, const void *obj){
  if (!d || !p_CFDictionarySetValue || !obj) return;
  CFStringRef k = sstr(key);
  if (k){ p_CFDictionarySetValue(d, k, obj); if (p_CFRelease) p_CFRelease(k); }
}
/* get helpers that create+release the key (the old call sites leaked one
 * CFString per read).  dgetk returns a BORROWED value (the dict owns it). */
static void *dgetk(CFDictionaryRef d, const char *key){
  if (!d || !p_CFDictionaryGetValue) return 0;
  CFStringRef k = sstr(key); void *v = 0;
  if (k){ v = (void*)p_CFDictionaryGetValue(d, k); if (p_CFRelease) p_CFRelease(k); }
  return v;
}
static s64 dgeti64k(CFDictionaryRef d, const char *key, s64 dflt){
  if (!d || !p_CFDictionaryGetValue || !p_CFDictionaryGetInt64) return dflt;
  CFStringRef k = sstr(key); s64 v = dflt;
  if (k){ if (p_CFDictionaryGetValue(d, k)) v = p_CFDictionaryGetInt64(d, k, 0);
          if (p_CFRelease) p_CFRelease(k); }
  return v;
}
/* MU1940's idle UDP receiver cannot see the shim's type-111 stream. Decline
 * low-power mode before stock opens the socket, not just in the later /info.
 * Only the control proposal needs a private copy; the caller owns request. */
static CFMutableDictionaryRef standard_setup(CFDictionaryRef request){
  if (!request || !g_cluster_advertised || !gate_active() ||
      !env_on("MIB3_SHIM_ENABLEDFEAT",1) || !env_on("MIB3_SHIM_INFO",1) ||
      !p_CFDictionaryCreateMutableCopy || !p_CFRelease || !p_CFDictionarySetValue ||
      !p_kCFLBooleanFalse || !*(void**)p_kCFLBooleanFalse ||
      !dgetk(request,"keepAliveLowPower") || dgetk(request,"streams")) return 0;
  CFMutableDictionaryRef copy = p_CFDictionaryCreateMutableCopy(0,0,request);
  if (copy) dseto(copy,"keepAliveLowPower",*(void**)p_kCFLBooleanFalse);
  return copy;
}

typedef struct { int w, h; int phy_w, phy_h; } geom_t;
static void cluster_geom(geom_t *g){ *g=(geom_t){1280,480,292,110}; }
/* px per mm in thousandths: the density the PHONE sees.  Logged at every advert
 * so a density change is a number in the record instead of an inference. */
static int geom_density_milli(const geom_t *g){
  return (g && g->phy_w > 0) ? (int)((1000L * (long)g->w) / (long)g->phy_w) : 0;
}

typedef struct { int x, y, w, h; int sx, sy, sw, sh; } va_rect;

/* The phone requires all six areas to retain the same full visible frame.
 * The manual presets remain addressable while independent centering is on. */
static int va_count(void){return CP_CUSTOM+1;}
static va_rect view_area(int index){
  const va_rect areas[] = {
    {0,0,1280,480,112,72,1056,312},
    {0,0,1280,480,368,56,544,344},
    {0,0,1280,480,240,104,800,232},
    {0,0,1280,480,496,72,288,280},
    {0,0,1280,480,420,56,440,344},
    {0,0,1280,480,display.left,display.top,display.width,display.height}
  };
  return areas[index];
}
static CFMutableDictionaryRef va_build_one(const va_rect *r)
{
  CFMutableDictionaryRef area, safe;
  if (!p_CFDictionaryCreateMutable || !p_kCFLDictKeyCB || !p_kCFLDictValCB) return 0;
  area = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
  safe = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
  if (!area || !safe){
    if (p_CFRelease){ if (safe) p_CFRelease(safe); if (area) p_CFRelease(area); }
    return 0;
  }
  dseti(area, "widthPixels",  (s64)r->w);
  dseti(area, "heightPixels", (s64)r->h);
  dseti(area, "originXPixels",(s64)r->x);
  dseti(area, "originYPixels",(s64)r->y);
  dseti(safe, "widthPixels",  (s64)r->sw);
  dseti(safe, "heightPixels", (s64)r->sh);
  dseti(safe, "originXPixels",(s64)r->sx);
  dseti(safe, "originYPixels",(s64)r->sy);
  dseto(area, "safeArea", safe);
  if (p_CFRelease) p_CFRelease(safe);
  return area;
}

static CFMutableArrayRef va_build(void){
  fn_CFArrayCreateMutable mka=(fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
  if (!mka || !p_kCFTypeArrayCallBacks || !p_CFArrayAppendValue || !p_CFRelease) return 0;
  CFMutableArrayRef va=mka(0,va_count(),p_kCFTypeArrayCallBacks);
  if (!va) return 0;
  for(int i=0;i<va_count();++i){
    va_rect r=view_area(i);
    CFMutableDictionaryRef area=va_build_one(&r);
    if(!area){p_CFRelease(va);return 0;}
    p_CFArrayAppendValue(va,area);
    p_CFRelease(area);
  }
  return va;
}
static void add_cluster_fields(CFMutableArrayRef *inArray){
  CFMutableDictionaryRef d = last_dict(inArray);
  if (!d){ logline("cluster","no dict to annotate"); return; }

  dseti(d,"type",111);
  dsetv(d,"initialURL",display.url);
  CFMutableArrayRef areas=va_build();
  if(areas){
    dseto(d,"viewAreas",areas);
    dseti(d,"initialViewArea",display.area);
    g_va_current=display.area;
    p_CFRelease(areas);
  }
}

#define MIB3_CLUSTER_TYPE  111

/* process-lifetime key/value cache: created once, never released (bounded, and
 * /info is a cold path so this is not a hot-loop allocation). */
static CFStringRef g_k_uid, g_k_uuid, g_k_name, g_k_type, g_k_props, g_k_ivs,
                   g_k_adj, g_k_corner, g_k_night, g_k_lui, g_k_luie,
                   g_k_dp, g_k_ef, g_k_displays, g_k_ox, g_k_oy, g_k_z,
                   g_v_ic, g_v_alt, g_v_va;
static int g_info_keys_ready = 0;
static void info_keys_init(void){
  if (g_info_keys_ready) return;
  g_k_uid      = sstr("uid");
  g_k_uuid     = sstr("uuid");
  g_k_name     = sstr("name");
  g_k_type     = sstr("type");
  g_k_props    = sstr("properties");
  g_k_ivs      = sstr("initialVideoStreams");
  g_k_adj      = sstr("adjacentViewAreas");
  g_k_corner   = sstr("cornerMasks");
  g_k_night    = sstr("nightMode");
  g_k_lui      = sstr("limitedUI");
  g_k_luie     = sstr("limitedUIElements");
  g_k_dp       = sstr("displayPanels");
  g_k_ef       = sstr("extendedFeatures");
  g_k_displays = sstr("displays");
  g_k_ox       = sstr("originXPixels");
  g_k_oy       = sstr("originYPixels");
  g_k_z        = sstr("zIndex");
  g_v_ic       = sstr("Instrument Cluster");
  g_v_alt      = sstr("altScreen");
  g_v_va       = sstr("viewAreas");
  /* Only latch once the CF runtime actually returned the strings: a first /info
   * that raced a not-yet-ready runtime must retry, not latch NULL forever. */
  if (g_k_uid && g_k_uuid && g_k_name && g_k_type && g_k_props && g_k_ivs &&
      g_k_adj && g_k_corner && g_k_night && g_k_lui && g_k_luie && g_k_dp &&
      g_k_ef && g_k_displays && g_k_ox && g_k_oy && g_k_z && g_v_ic && g_v_alt &&
      g_v_va)
    g_info_keys_ready = 1;
}

static int is_array(CFTypeRef v){
  return v && p_CFGetTypeID && p_CFArrayGetTypeID &&
         (p_CFGetTypeID(v) == p_CFArrayGetTypeID());
}
static int is_dict(CFTypeRef v){
  return v && p_CFGetTypeID && p_CFDictionaryGetTypeID &&
         (p_CFGetTypeID(v) == p_CFDictionaryGetTypeID());
}
static s64 dict_i64(CFDictionaryRef d, CFStringRef k){
  if (!p_CFDictionaryGetValue || !p_CFDictionaryGetInt64 || !d || !k) return 0;
  if (!p_CFDictionaryGetValue(d, k)) return 0;          /* absent -> 0 */
  return p_CFDictionaryGetInt64(d, k, 0);
}

/* Does the display list already carry a type-111 (cluster) entry?  Makes the
 * advertisement idempotent PER DISPLAY LIST, not per process: LG rebuilds
 * `displays` on every session, so the old once-per-process latch meant only the
 * FIRST plug after injection advertised -- every later plug still claimed
 * altScreen while showing one display, the contradiction that kills the session. */
static int array_has_cluster(CFMutableArrayRef *inArray){
  if (!inArray || !*inArray) return 0;
  if (!p_CFArrayGetCount || !p_CFArrayGetValueAtIndex || !p_CFGetTypeID ||
      !p_CFDictionaryGetTypeID || !p_CFDictionaryGetValue || !p_CFDictionaryGetInt64)
    return 0;
  info_keys_init();
  if (!g_info_keys_ready || !g_k_type) return 0;
  CFArrayRef a = *inArray;
  CFIndex n = p_CFArrayGetCount(a), i;
  int want = (int)env_num("MIB3_SHIM_TYPE", MIB3_CLUSTER_TYPE);
  for (i = 0; i < n; i++){
    CFTypeRef e = p_CFArrayGetValueAtIndex(a, i);
    if (!e || p_CFGetTypeID(e) != p_CFDictionaryGetTypeID()) continue;
    if (!p_CFDictionaryGetValue((CFDictionaryRef)e, g_k_type)) continue;
    if ((int)p_CFDictionaryGetInt64((CFDictionaryRef)e, g_k_type, 0) == want) return 1;
  }
  return 0;
}

/* one initialVideoStreams entry: {originXPixels,originYPixels,uuid,zIndex}
 * (CarKit CARStreamInfo::initWithDictionary).  uuidRef is borrowed. */
static CFMutableDictionaryRef mk_stream(CFStringRef uuidRef){
  if (!p_CFDictionaryCreateMutable || !p_kCFLDictKeyCB || !p_kCFLDictValCB) return 0;
  CFMutableDictionaryRef d = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
  if (!d) return 0;
  if (p_CFDictionarySetInt64){
    p_CFDictionarySetInt64(d, g_k_ox, 0);
    p_CFDictionarySetInt64(d, g_k_oy, 0);
    p_CFDictionarySetInt64(d, g_k_z, 0);
  }
  if (uuidRef && p_CFDictionarySetValue) p_CFDictionarySetValue(d, g_k_uuid, uuidRef);
  return d;
}
static CFMutableArrayRef mk_stream_array(CFStringRef uuidRef){
  fn_CFArrayCreateMutable mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
  if (!mka || !p_kCFTypeArrayCallBacks) return 0;
  CFMutableArrayRef a = mka(0,1,p_kCFTypeArrayCallBacks);
  if (!a) return 0;
  CFMutableDictionaryRef s = mk_stream(uuidRef);
  if (s){ p_CFArrayAppendValue(a, s); if (p_CFRelease) p_CFRelease(s); } /* array retains */
  return a;
}
static CFMutableArrayRef mk_empty_array(void){
  fn_CFArrayCreateMutable mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
  return (mka && p_kCFTypeArrayCallBacks) ? mka(0,0,p_kCFTypeArrayCallBacks) : 0;
}

/* Complete ONE display dict to the modern schema.  is_cluster adds
 * name+properties (the "Instrument Cluster" marks).  Idempotent: a key already
 * present is left alone (a later /info may re-request the same cached dict). */
static int info_complete_entry(CFMutableDictionaryRef d, int is_cluster, s64 night){
  if (!d || !p_CFDictionarySetValue || !p_CFDictionaryGetValue) return 0;
  CFTypeRef uuidv = p_CFDictionaryGetValue(d, g_k_uuid);
  if (!is_dict(d)) return 0;

  /* uid = uuid  (CarKit and displayPanels both read "uid"; a missing uid makes
   * CRDisplayInfo init return nil -> the whole displays array is rejected). */
  if (uuidv && !p_CFDictionaryGetValue(d, g_k_uid)) p_CFDictionarySetValue(d, g_k_uid, uuidv);

  if (is_cluster){
    if (!p_CFDictionaryGetValue(d, g_k_name)) p_CFDictionarySetValue(d, g_k_name, g_v_ic);
    if (!p_CFDictionaryGetValue(d, g_k_props)){
      CFMutableArrayRef pr = mk_empty_array();
      if (pr && g_v_ic) p_CFArrayAppendValue(pr, g_v_ic);
      if (pr){ p_CFDictionarySetValue(d, g_k_props, pr); if (p_CFRelease) p_CFRelease(pr); }
    }
  }

  /* per-display scalars a real HU sends; incomplete dicts are accepted at ADD
   * but rejected at SESSION start (0 s teardown). */
  if (p_CFDictionarySetInt64){
    if (!p_CFDictionaryGetValue(d, g_k_corner)){
      /* cornerMasks goes on the wire as a BOOLEAN (false), not an int. */
      void *bf = p_kCFLBooleanFalse ? *(void**)p_kCFLBooleanFalse : 0;
      if (bf && p_CFDictionarySetValue) p_CFDictionarySetValue(d, g_k_corner, bf);
      else p_CFDictionarySetInt64(d, g_k_corner, 0);
    }
    if (!p_CFDictionaryGetValue(d, g_k_lui))    p_CFDictionarySetInt64(d, g_k_lui, 0);
    /* NIGHT: FILL, NEVER OVERWRITE.  An existing key is left exactly as the car
     * provided it -- this used to poke the key on BOTH entries and could
     * overwrite the unit's own value on the MAIN display.  The caller picks the
     * fill value; the MIRROR block below tracks the live mode on the cluster. */
    if (!p_CFDictionaryGetValue(d, g_k_night))
      p_CFDictionarySetInt64(d, g_k_night, night);
  }
  if (!p_CFDictionaryGetValue(d, g_k_luie)){
    CFMutableArrayRef luie = mk_empty_array();
    if (luie){ p_CFDictionarySetValue(d, g_k_luie, luie); if (p_CFRelease) p_CFRelease(luie); }
  }

  /* initialVideoStreams -- REQUIRED, present and NON-empty. */
  if (!p_CFDictionaryGetValue(d, g_k_ivs) && uuidv){
    CFMutableArrayRef ivs = mk_stream_array((CFStringRef)uuidv);
    if (ivs){ p_CFDictionarySetValue(d, g_k_ivs, ivs); if (p_CFRelease) p_CFRelease(ivs); }
  }

  /* adjacentViewAreas -- present (may be empty) on the cluster. */
  if (is_cluster && !p_CFDictionaryGetValue(d, g_k_adj)){
    CFMutableArrayRef adj = mk_empty_array();
    if (adj){ p_CFDictionarySetValue(d, g_k_adj, adj); if (p_CFRelease) p_CFRelease(adj); }
  }
  return 1;
}

/* displayPanels: a panel per display with uid="{uuid}-panel", the display's
 * size, properties (showsInstruments for the cluster) and
 * initialVideoStreams=[{uuid}].  The previous code set displayPanels = the same
 * `displays` array. */
static void panels_build(CFMutableDictionaryRef info){
  CFTypeRef dv;
  fn_CFArrayCreateMutable mka;
  CFMutableArrayRef panels;
  CFStringRef k_sh;
  CFIndex n, i;
  info_keys_init();
  if (!g_info_keys_ready || !p_CFDictionaryGetValue || !p_CFDictionaryCreateMutable) return;
  dv = p_CFDictionaryGetValue(info, g_k_displays);
  if (!is_array(dv)) return;
  mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
  if (!mka || !p_kCFTypeArrayCallBacks) return;
  panels = mka(0,0,p_kCFTypeArrayCallBacks);
  if (!panels) return;
  k_sh = sstr("showsInstruments");
  n = p_CFArrayGetCount((CFArrayRef)dv);
  for (i = 0; i < n; i++){
    CFMutableDictionaryRef d = (CFMutableDictionaryRef)p_CFArrayGetValueAtIndex((CFArrayRef)dv, i);
    CFStringRef uuid; CFMutableDictionaryRef panel;
    char ub[64]; char pb[80]; unsigned long k = 0, j = 0;
    if (!is_dict(d)) continue;
    uuid = (CFStringRef)p_CFDictionaryGetValue(d, g_k_uuid);
    if (!uuid || !p_CFStringGetCString) continue;
    ub[0] = 0;
    if (!p_CFStringGetCString(uuid, ub, sizeof(ub), K128)) continue;
    while (ub[k] && k < 60){ pb[k] = ub[k]; k++; }
    while (j < 8 && k < 79){ pb[k++] = "-panel"[j++]; }  /* uid = uuid + "-panel" */
    pb[k] = 0;
    panel = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
    if (!panel) continue;
    { CFStringRef puid = p_CFStringCreateWithCString(0, pb, K128);
      if (puid){ dseto(panel, "uid", puid); if (p_CFRelease) p_CFRelease(puid); } }
    dseti(panel, "widthPixels",   dgeti64k(d, "widthPixels", 0));
    dseti(panel, "heightPixels",  dgeti64k(d, "heightPixels", 0));
    dseti(panel, "widthPhysical", dgeti64k(d, "widthPhysical", 0));
    dseti(panel, "heightPhysical",dgeti64k(d, "heightPhysical", 0));
    { int iscl = ((int)dict_i64(d, g_k_type) == MIB3_CLUSTER_TYPE);
      CFMutableArrayRef pr = mk_empty_array();
      if (pr){ if (iscl && k_sh) p_CFArrayAppendValue(pr, k_sh); dseto(panel, "properties", pr); if (p_CFRelease) p_CFRelease(pr); } }
    { CFMutableArrayRef ivs = mk_stream_array(uuid);
      if (ivs){ dseto(panel, "initialVideoStreams", ivs); if (p_CFRelease) p_CFRelease(ivs); } }
    p_CFArrayAppendValue(panels, panel);
    if (p_CFRelease) p_CFRelease(panel);
  }
  logkv("info","displayPanels count",(u64)p_CFArrayGetCount(panels),0);
  dseto(info, "displayPanels", panels);
  if (p_CFRelease) p_CFRelease(panels);   /* info retains it */
}

static int info_complete(CFMutableDictionaryRef info){
  if (!info || !p_CFDictionaryGetValue || !p_CFArrayGetCount ||
      !p_CFArrayGetValueAtIndex) return 0;
  info_keys_init();
  if (!g_info_keys_ready){ logline("info","keys unavailable -- skipped"); return 0; }

  CFTypeRef dv = p_CFDictionaryGetValue(info, g_k_displays);
  if (!is_array(dv)){ logline("info","no displays array in /info"); return 0; }
  CFArrayRef arr = (CFArrayRef)dv;
  CFIndex n = p_CFArrayGetCount(arr), i;

  CFMutableDictionaryRef cluster = 0, main = 0;
  for (i = 0; i < n; i++){
    CFTypeRef e = p_CFArrayGetValueAtIndex(arr, i);
    if (!is_dict(e)) continue;
    s64 t = dict_i64((CFDictionaryRef)e, g_k_type);
    if ((int)t == MIB3_CLUSTER_TYPE && !cluster) cluster = (CFMutableDictionaryRef)e;
    else if (!main) main = (CFMutableDictionaryRef)e;   /* display-0 / main */
  }
  if (!cluster){ logline("info","no cluster entry in displays -- publish nothing"); return 0; }

  { s64 night = main ? dict_i64((CFDictionaryRef)main, g_k_night) : 0;
    g_night_mode = night;   /* the value the debug-force path sends as setNightMode */
    if (main && env_on("MIB3_SHIM_MAINMOD",1)) info_complete_entry(main, 0, night);
    info_complete_entry(cluster, 1, night); }

  {
    CFTypeRef mnv = main ? p_CFDictionaryGetValue(main, g_k_night) : 0;
    g_night_mode = (s64)dict_i64(main ? (CFDictionaryRef)main : 0, g_k_night);
    if (mnv && p_CFDictionarySetValue) {
      p_CFDictionarySetValue(cluster, g_k_night, mnv);
      logkv("info", "cluster nightMode mirrored from main", 1, 0);
    } else if (p_CFDictionarySetInt64 && !p_CFDictionaryGetValue(cluster, g_k_night)) {
      p_CFDictionarySetInt64(cluster, g_k_night, 0);
      logline("info", "cluster nightMode: main had none -- defaulted 0 (day)");
    }
  }

  if (env_on("MIB3_SHIM_PANELS",1)) panels_build(info);
  else p_CFDictionarySetValue(info, g_k_dp, arr);
  (void)arr;
  {
    CFMutableArrayRef ef = mk_empty_array();
    if (ef){
      /* carry over any existing strings except the two we control */
      CFTypeRef cur = p_CFDictionaryGetValue(info, g_k_ef);
      if (is_array(cur)){
        CFIndex m = p_CFArrayGetCount((CFArrayRef)cur), j;
        for (j = 0; j < m; j++){
          CFTypeRef s = p_CFArrayGetValueAtIndex((CFArrayRef)cur, j);
          if (s && p_CFStringGetCString){
            char tmp[64]; tmp[0]=0;
            if (p_CFStringGetCString((CFStringRef)s, tmp, sizeof(tmp), K128)){
              const char *a="altScreen", *b="viewAreas"; int ka=0, kb=0;
              while (a[ka] && tmp[ka] && a[ka]==tmp[ka]) ka++;
              while (b[kb] && tmp[kb] && b[kb]==tmp[kb]) kb++;
              if ((a[ka]==0 && tmp[ka]==0) || (b[kb]==0 && tmp[kb]==0)) continue;
              p_CFArrayAppendValue(ef, s);
            }
          }
        }
      }
      if (env_on("MIB3_SHIM_EXTFEAT",1)){    /* /info advertises the pair; the +0x3E gate is SETUP's */
        if (g_v_alt) p_CFArrayAppendValue(ef, g_v_alt);
        if (g_v_va)  p_CFArrayAppendValue(ef, g_v_va);
      }
      p_CFDictionarySetValue(info, g_k_ef, ef);
      if (p_CFRelease) p_CFRelease(ef);
    }
  }
  logline("info","completed: uid/properties/initialVideoStreams + displayPanels + extendedFeatures");
  logkv("info","displays count",(u64)n,0);
  return 1;
}

static int ic_in_frame(CFTypeRef area, CFTypeRef *safeOut)
{
  CFTypeRef s;
  int vx, vy, vw, vh, sx = 0, sy = 0, sw = 0, sh = 0;
  if (!is_dict(area)) return -1;
  vx = (int)dgeti64k((CFDictionaryRef)area, "originXPixels", 0);
  vy = (int)dgeti64k((CFDictionaryRef)area, "originYPixels", 0);
  vw = (int)dgeti64k((CFDictionaryRef)area, "widthPixels", 0);
  vh = (int)dgeti64k((CFDictionaryRef)area, "heightPixels", 0);
  s  = dgetk((CFDictionaryRef)area, "safeArea");
  if (safeOut) *safeOut = s;
  if (!is_dict(s)) return -1;
  sx = (int)dgeti64k((CFDictionaryRef)s, "originXPixels", 0);
  sy = (int)dgeti64k((CFDictionaryRef)s, "originYPixels", 0);
  sw = (int)dgeti64k((CFDictionaryRef)s, "widthPixels", 0);
  sh = (int)dgeti64k((CFDictionaryRef)s, "heightPixels", 0);
  if (vw <= 0 || vh <= 0 || sw <= 0 || sh <= 0) return 0;
  return (sx >= vx && sy >= vy && sx + sw <= vx + vw && sy + sh <= vy + vh) ? 1 : 0;
}
static int ic_arr_has(CFTypeRef arr, const char *want)
{
  CFIndex i, n;
  if (!is_array(arr) || !p_CFStringGetCString) return 0;
  n = p_CFArrayGetCount((CFArrayRef)arr);
  for (i = 0; i < n; i++){
    CFTypeRef s = p_CFArrayGetValueAtIndex((CFArrayRef)arr, i);
    char tmp[64]; int k = 0;
    if (!s) continue;
    tmp[0] = 0;
    if (!p_CFStringGetCString((CFStringRef)s, tmp, sizeof(tmp), K128)) continue;
    while (want[k] && tmp[k] && want[k] == tmp[k]) k++;
    if (want[k] == 0 && tmp[k] == 0) return 1;
  }
  return 0;
}
static int info_check(CFMutableDictionaryRef info)
{
  CFTypeRef dv, cl = 0, va, pa, ef;
  CFIndex n = 0, i;
  int cli = -1, areas = 0, inside = 0, ix = -1, ivs = 0;
  int ctype = 0, cw = 0, ch = 0, cpw = 0, cph = 0;
  int panels = 0, wm = 0, hm = 0, pm = 0, mk = 0;
  int alt = 0, vaf = 0, mismatch = 0;
  info_keys_init();
  if (!g_info_keys_ready) return 0;
  if (!info){ logline("infocheck","no dict"); return 0; }
  dv = dgetk(info, "displays");
  if (!is_array(dv)){ logline("infocheck","no displays array"); return 0; }
  n = p_CFArrayGetCount((CFArrayRef)dv);
  for (i = 0; i < n; i++){
    CFTypeRef e = p_CFArrayGetValueAtIndex((CFArrayRef)dv, i);
    if (!is_dict(e)) continue;
    if ((int)dict_i64((CFDictionaryRef)e, g_k_type) == MIB3_CLUSTER_TYPE){ cl = e; cli = (int)i; break; }
  }
  if (!cl){
    logline("infocheck","no cluster entry -- nothing to check (publishes nothing)");
    return 0;
  }
  ctype = (int)dict_i64((CFDictionaryRef)cl, g_k_type);
  cw  = (int)dgeti64k((CFDictionaryRef)cl, "widthPixels", 0);
  ch  = (int)dgeti64k((CFDictionaryRef)cl, "heightPixels", 0);
  cpw = (int)dgeti64k((CFDictionaryRef)cl, "widthPhysical", 0);
  cph = (int)dgeti64k((CFDictionaryRef)cl, "heightPhysical", 0);
  /* initialVideoStreams: present and NON-empty */
  { CFTypeRef v = dgetk((CFDictionaryRef)cl, "initialVideoStreams");
    if (is_array(v)) ivs = (int)p_CFArrayGetCount((CFArrayRef)v); }
  if (ivs < 1) mismatch++;
  /* view areas: count, every safeArea inside its frame, initial index in range */
  va = dgetk((CFDictionaryRef)cl, "viewAreas");
  if (is_array(va)){
    areas = (int)p_CFArrayGetCount((CFArrayRef)va);
    for (i = 0; i < areas; i++){
      CFTypeRef a = p_CFArrayGetValueAtIndex((CFArrayRef)va, i);
      if (ic_in_frame(a, 0) == 1) inside++;
    }
  }
  ix = (int)dgeti64k((CFDictionaryRef)cl, "initialViewArea", 0);
  if (areas < 1 || inside != areas) mismatch++;
  if (ix < 0 || (areas > 0 && ix >= areas)) mismatch++;
  /* displayPanels: one per display, same geometry as the display, cluster marked */
  pa = dgetk(info, "displayPanels");
  if (is_array(pa)){
    panels = (int)p_CFArrayGetCount((CFArrayRef)pa);
    for (i = 0; i < panels && i < n; i++){
      CFTypeRef p = p_CFArrayGetValueAtIndex((CFArrayRef)pa, i);
      CFTypeRef d = p_CFArrayGetValueAtIndex((CFArrayRef)dv, i);
      CFTypeRef pr;
      if (!is_dict(p) || !is_dict(d)) continue;
      if ((int)dgeti64k((CFDictionaryRef)p, "widthPixels", -1)  == (int)dgeti64k((CFDictionaryRef)d, "widthPixels", -2))  wm++;
      if ((int)dgeti64k((CFDictionaryRef)p, "heightPixels", -1) == (int)dgeti64k((CFDictionaryRef)d, "heightPixels", -2)) hm++;
      if ((int)dgeti64k((CFDictionaryRef)p, "widthPhysical", -1) == (int)dgeti64k((CFDictionaryRef)d, "widthPhysical", -2) &&
          (int)dgeti64k((CFDictionaryRef)p, "heightPhysical", -1) == (int)dgeti64k((CFDictionaryRef)d, "heightPhysical", -2)) pm++;
      pr = dgetk((CFDictionaryRef)p, "properties");
      if (ic_arr_has(pr, "showsInstruments")) mk++;
    }
    if (panels != (int)n) mismatch++;
    if (wm != panels || hm != panels || pm != panels) mismatch++;
  } else mismatch++;
  /* features: both-ways contract with the display count */
  ef = dgetk(info, "extendedFeatures");
  alt = ic_arr_has(ef, "altScreen");
  vaf = ic_arr_has(ef, "viewAreas");
  if (!alt || !vaf) mismatch++;
  if (alt && (int)n < 2) mismatch++;
  (void)ctype;
  logkv("infocheck","displays",(u64)(unsigned)n,0);
  logkv("infocheck","cluster index",(u64)(unsigned)cli,0);
  logkv("infocheck","cluster type",(u64)(unsigned)ctype,0);
  logkv("infocheck","cluster w",(u64)(unsigned)cw,0);
  logkv("infocheck","cluster h",(u64)(unsigned)ch,0);
  logkv("infocheck","cluster wPhys",(u64)(unsigned)cpw,0);
  logkv("infocheck","cluster hPhys",(u64)(unsigned)cph,0);
  logkv("infocheck","cluster initialVideoStreams",(u64)(unsigned)ivs,0);
  logkv("infocheck","viewAreas declared",(u64)(unsigned)areas,0);
  logkv("infocheck","viewAreas inside frame",(u64)(unsigned)inside,0);
  logkv("infocheck","initialViewArea",(u64)(unsigned)ix,0);
  logkv("infocheck","panels",(u64)(unsigned)panels,0);
  logkv("infocheck","panels size match",(u64)(unsigned)wm,0);
  logkv("infocheck","panels phys match",(u64)(unsigned)pm,0);
  logkv("infocheck","panels showsInstruments",(u64)(unsigned)mk,0);
  logkv("infocheck","extFeatures altScreen",(u64)(unsigned)alt,0);
  logkv("infocheck","extFeatures viewAreas",(u64)(unsigned)vaf,0);
  logkv("infocheck","VERDICT mismatch",(u64)(unsigned)mismatch,0);
  return mismatch == 0;
}

#define SCREEN_SOCK_QOS    0xc
#define TIMESYNC_CB1_RVA   0x13b84   /* FUN_00113b84  (unexported) */
#define TIMESYNC_CB2_RVA   0x13b48   /* FUN_00113b48  (unexported) */
#define CHACHA_DERIVE_RVA  0x163d8   /* FUN_001163d8  (unexported) */

/* build {type:.., params:..}; params is consumed (retained by the cmd dict,
 * our +1 released here after SendCommand returns, per the stock pattern). */

#define CMD_ACK_SLOTS 8
typedef struct {
  volatile int  inuse;
  volatile unsigned gen;
  volatile int  idx;
  char          type[24];
} cmd_ack_slot;
static cmd_ack_slot g_ack_slots[CMD_ACK_SLOTS];
static volatile int g_ack_rr = 0;
/* counters, so one grep shows the health of the whole command channel */
static volatile long g_ack_ok = 0, g_ack_refused = 0, g_ack_stale = 0;

static void cmd_ack_name(int idx)
{
  if (idx == 0)        logline("cluster/cmd/ack","viewarea index 0 (full panel) APPLIED");
  else if (idx < 0)    logline("cluster/cmd/ack","(not a view-area command)");
  else                 logkv("cluster/cmd/ack","viewarea index APPLIED",(u64)(u32)idx,0);
}

/* The completion callback.  Return type is void; the stock pattern in
 * libAirPlay's ProcessFrames response path is a plain function pointer with this
 * exact 3-argument shape. */
static void cmd_completion(int status, void *resp, void *ctx)
{
  cmd_ack_slot *s = (cmd_ack_slot *)ctx;
  (void)resp;                       /* deliberately untouched: CF object, other thread */
  if (!s) return;
  if (s->gen != g_cmd_gen){
    /* A superseded type-111 session's late reply.  Dropped, never applied --
     * acting on it would command a session that no longer exists. */
    g_ack_stale++;
    logkv("cluster/cmd/ack/stale","status",(u64)(u32)status,0);
    logline("cluster/cmd/ack/stale", s->type);
    return;
  }
  if (status == 0) g_ack_ok++; else g_ack_refused++;
  logkv("cluster/cmd/ack","status (0=accepted)",(u64)(u32)status,0);
  logline("cluster/cmd/ack/type", s->type);
  if (s->idx >= 0){
    if (status == 0){
      /* the phone APPLIED the view-area switch -- only now do we believe it */
      g_va_current = s->idx;
      logkv("cluster/va/applied","index",(u64)(u32)s->idx,0);
      cmd_ack_name(s->idx);
    } else {
      /* refused: g_va_current is deliberately NOT moved.  The display is
       * whatever it was before; this is a logged no-op. */
      logkv("cluster/va/refused","index",(u64)(u32)s->idx,0);
    }
  }
  if (status != 0) logline("cluster/cmd/ack/refused", s->type);
}

/* hand out the next slot for a command of `type` (idx<0 = no view-area index) */
static cmd_ack_slot *cmd_ack_take(const char *type, int idx)
{
  cmd_ack_slot *s;
  int n = g_ack_rr;
  g_ack_rr = (n + 1) % CMD_ACK_SLOTS;
  s = &g_ack_slots[n];
  { int i = 0; while (type && type[i] && i < (int)sizeof(s->type) - 1){ s->type[i] = type[i]; i++; }
    s->type[i] = 0; }
  s->idx   = idx;
  s->gen   = g_cmd_gen;
  s->inuse = 1;
  return s;
}

static int ship_cmd_i(void *session, const char *type, CFMutableDictionaryRef params, int va_idx)
{
  if (!session || !p_SendCommand || !p_CFDictionaryCreateMutable ||
      !p_CFDictionarySetValue || !p_kCFLDictKeyCB || !p_kCFLDictValCB || !p_CFRelease)
    return -1;

  if (env_on("MIB3_SHIM_CMDGEN",1)){
    if (session != g_cmd_session){
      logline("cluster/cmd/skipped-superseded", type);
      return -2;
    }

    if (env_on("MIB3_SHIM_CMDALIVE",1) &&
        *(volatile signed char*)((char*)session + 0x446) == 0){
      logline("cluster/cmd/skipped-session-not-started", type);
      return -3;
    }
  }
  CFMutableDictionaryRef cmd = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
  if (!cmd) return -1;
  int rc = -1;
  {
    /* THE "type" KEY: this used to pass sstr(type) as the dictionary KEY, so
     * every command went out as {"<name>": "<name>", "params": {...}} -- with NO
     * "type" key -- while iOS dispatches on {"type": "<name>", "params": {...}}.
     * All four commands were therefore shipped in a shape the phone does not
     * recognise. */
    CFStringRef kt = sstr("type"), kp = sstr("params"), vt = sstr(type);
    if (kt && kp && vt && params){
      p_CFDictionarySetValue(cmd, kt, vt);
      p_CFDictionarySetValue(cmd, kp, params);
      /* COMPLETION: MIB3_SHIM_CMDACK=1 (default) passes a real callback so the
       * phone's verdict is visible in the log; =0 is the old call,
       * SendCommand(session, cmd, 0, 0). */
      if (env_on("MIB3_SHIM_CMDACK",1)){
        cmd_ack_slot *slot = cmd_ack_take(type, va_idx);
        rc = p_SendCommand(session, cmd, (void*)cmd_completion, slot);
      } else {
        rc = p_SendCommand(session, cmd, 0, 0);  /* serialized onto the session's own control queue */
      }
    }
    if (p_CFRelease){ if (vt) p_CFRelease(vt); if (kp) p_CFRelease(kp); if (kt) p_CFRelease(kt); }
  }
  p_CFRelease(cmd);                            /* caller releases after SendCommand returns (stock pattern) */
  return rc;
}
static int ship_cmd(void *session, const char *type, CFMutableDictionaryRef params)
{
  return ship_cmd_i(session, type, params, -1);
}
/* params dict with the cluster display uuid preset */
static CFMutableDictionaryRef cmd_params_uuid(void)
{
  if (!p_CFDictionaryCreateMutable || !p_kCFLDictKeyCB || !p_kCFLDictValCB) return 0;
  CFMutableDictionaryRef p = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
  if (!p) return 0;
  if (!g_cluster_uuid_str[0]) return p;        /* no uuid yet -- caller checks */
  { CFStringRef k = sstr("uuid"), v = sstr(g_cluster_uuid_str);
    if (k && v) p_CFDictionarySetValue(p, k, v);
    if (p_CFRelease){ if (v) p_CFRelease(v); if (k) p_CFRelease(k); } }
  return p;
}
static void cluster_send_showui(void *session, const char *why)
{
  if (!gate_active() || !session) return;
  if (!g_cluster_uuid_str[0]){ logline("cluster/cmd","showUI skipped (no cluster uuid)"); return; }
  CFMutableDictionaryRef p = cmd_params_uuid();
  if (!p) return;
  { const char *url = g_cluster_url[0] ? g_cluster_url : CLUSTER_URL_DEFAULT;
    CFStringRef k = sstr("url"), v = sstr(url);
    if (k && v) p_CFDictionarySetValue(p, k, v);
    if (p_CFRelease){ if (v) p_CFRelease(v); if (k) p_CFRelease(k); } }
  int rc = ship_cmd(session, "showUI", p);
  logkv("cluster/cmd","showUI rc",(u64)(u32)rc,0);
  logline("cluster/cmd/showui-why", why);
  if (p_CFRelease) p_CFRelease(p);
}
/* iOS restarts its AltScreen encoder for each request. Coalesce overlapping
 * events, but retain a bind that arrived inside the cooldown until an IDR. */
#define KEYFRAME_COOLDOWN_MS 500
#define KEYFRAME_INTERVAL_MS 2000
static u64 g_kf_seen_ms, g_kf_req_ms, g_kf_reqs;
static int g_bind_pending;

static void cluster_send_forcekeyframe(void *session, const char *why)
{
  if (!gate_active() || !session) return;
  if (!g_cluster_uuid_str[0]){ logline("cluster/cmd","forceKeyFrame skipped (no cluster uuid)"); return; }
  u64 now = mono_ms();
  if (g_kf_req_ms && now - g_kf_req_ms < KEYFRAME_COOLDOWN_MS) return;
  CFMutableDictionaryRef p = cmd_params_uuid();
  if (!p) return;
  g_kf_req_ms = now;
  g_kf_reqs++;
  g_bind_pending = 0;
  int rc = ship_cmd(session, "forceKeyFrame", p);
  logkv("cluster/cmd","forceKeyFrame ship rc (NOT phone action)",(u64)(u32)rc,0);
  logline("cluster/cmd/idr-why", why);
  if (p_CFRelease) p_CFRelease(p);
}
/* CLOCK, monotonic, milliseconds -- used by the recovery-point pump.
 * Prefers the libc symbol; falls back to syscall(2) so nothing here depends on a
 * libc header (this file is built -nostdlib).  If BOTH are unavailable the pump
 * cannot time anything, so say so once -- a silently disabled fix is the worst
 * outcome (that mistake has already cost a session: see MIB3_SHIM_CMDALIVE). */
typedef struct { long sec; long nsec; } mib3_ts;
static long (*p_clock_gettime)(int, void*);
static int  g_clock_warned = 0;

static u64 mono_ms(void)
{
  mib3_ts t;
  t.sec = 0; t.nsec = 0;
  if (!p_clock_gettime && !p_syscall){
    extern void *dlsym(void*, const char*);
    p_clock_gettime = (long(*)(int,void*)) dlsym(RTLD_DEFAULT, "clock_gettime");
    if (!p_clock_gettime)
      p_syscall = (long(*)(long,...)) dlsym(RTLD_DEFAULT, "syscall");
  }
  if (p_clock_gettime) p_clock_gettime(1 /*CLOCK_MONOTONIC*/, &t);
  else if (p_syscall)  p_syscall(113 /*__NR_clock_gettime*/, 1, &t);
  else if (!g_clock_warned) { g_clock_warned = 1; logline("cluster/cmd","NO CLOCK -- periodic recovery points DISABLED"); }
  return (u64)t.sec * 1000u + (u64)t.nsec / 1000000u;
}

static u64  g_au_last_ms;      /* when the last video AU ARRIVED */
static u64  g_au_fed;          /* VIDEO AUs handed to the sink (records are 2x this: cfg + frame) */
static int  g_gap_resume;      /* set when AU flow resumes after a pause (scene change) */
static u64  g_flag_changes;    /* opcode-1 flag transitions this process (diagnostic only) */

static u64 g_showui_retry_ms = 0;

static void cluster_showui_retry(void *session)
{
  if (!session || !g_showui_retry_ms) return;
  { u64 now = mono_ms();
    if (now < g_showui_retry_ms) return;
    g_showui_retry_ms = 0;
    cluster_send_showui(session, "delayed-activation"); }
}

static void cluster_idr_pump(void *session)
{
  if (!gate_active() || !session) return;
  /* before every gate below: a paused phone must not swallow the re-activation */
  cluster_showui_retry(session);
  /* An idle map cannot satisfy a new takeover without an explicit refresh. */
  if (g_bind_pending) cluster_send_forcekeyframe(session, "sender-bound");
}

/* Only advancing video needs periodic recovery. A poll tick after the last
 * picture must never restart a paused encoder, even once. */
static void cluster_delta_recovery(void *session)
{
  u64 iv = env_num("MIB3_SHIM_IDR_MS", KEYFRAME_INTERVAL_MS);
  if (!iv || g_au_last_ms - g_kf_seen_ms < iv || g_au_last_ms - g_kf_req_ms < iv)
    return;
  cluster_send_forcekeyframe(session, "periodic-recovery-point");
}

/* Poll the stream socket for at most `wait_ms`, then let the recovery-point
 * pump run.  Without this the receiver thread blocks in read() for as long as
 * the phone is quiet and NOTHING can be requested exactly when a fresh
 * recovery point is most needed.  Returns 1 when the socket is readable. */
static int cluster_wait_frame(int fd, void *session, int wait_ms)
{
  struct pollfd { int fd; short events; short revents; } pfd[2] = {
    {fd, 1, 0}, {hlp_fd, 1, 0}
  };
  extern int poll(void*, unsigned long, int);
  int pr = poll(pfd, 2, wait_ms);
  if (pr > 0 && pfd[1].revents){
    unsigned char request;
    long n = recv(hlp_fd, &request, 1, MIB3_MSG_DONTWAIT);
    if (n == 1 && request == MIB3_HELP_KEYFRAME) g_bind_pending = 1;
    if (!n || (pfd[1].revents & (8 | 16 | 32))){
      helper_close();
      g_bind_pending = 0;
    }
  }
  helper_reattach_pump();            /* static-map reattach: see the note at the pump */
  cluster_idr_pump(session);
  return pr > 0 && pfd[0].revents;
}

static void cluster_send_nightmode(void *session)
{
  if (!gate_active() || !session) return;

  if (!getenv("MIB3_SHIM_NIGHT")) return;
  if (!g_cluster_uuid_str[0]) return;
  CFMutableDictionaryRef p = cmd_params_uuid();
  if (!p) return;
  dseti(p, "nightMode", (s64)(g_night_mode ? 1 : 0));
  int rc = ship_cmd(session, "setNightMode", p);
  g_night_applied = g_night_mode;
  logkv("cluster/cmd","setNightMode rc",(u64)(u32)rc,0);
  if (p_CFRelease) p_CFRelease(p);
}

static void night_flag_update(unsigned char flags, const char *tag)
{
  static signed char prev = -1;
  static u64 last_log = 0;
  if (prev != (signed char)flags){
    u64 now = mono_ms();
    g_flag_changes++;
    prev = (signed char)flags;
    if (last_log == 0 || now - last_log >= 5000){
      last_log = now;
      logkv(tag, "config flags (observed only, NOT a mode signal)", (u64)flags, 0);
      logkv(tag, "  flag changes so far", g_flag_changes, 0);
    }
  }
}

static int cluster_send_viewarea(void *session, int index, int dur_ms, const char *why)
{
  CFMutableDictionaryRef p;
  fn_CFArrayCreateMutable mka;
  CFMutableArrayRef adj;
  int rc;
  if (!session || !gate_active()) return -1;
  if (index < 0 || index >= va_count()){
    logkv("cluster/va/cmd","index out of range (declared count)",(u64)(u32)va_count(),0);
    logline("cluster/va/cmd","refused locally -- no command sent");
    return -1;
  }
  if (!g_cluster_uuid_str[0]){ logline("cluster/va/cmd","skipped (no cluster uuid)"); return -1; }
  mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
  if (!mka || !p_kCFTypeArrayCallBacks || !p_CFArrayAppendInt64){
    logline("cluster/va/cmd","skipped (CF helpers missing)");
    return -1;
  }
  p = cmd_params_uuid();
  if (!p) return -1;
  dseti(p, "viewAreaIndex", (s64)index);
  dseti(p, "animationDurationMillis", (s64)(dur_ms > 0 ? dur_ms : 250));
  adj = mka(0, index == 0 ? 0 : 1, p_kCFTypeArrayCallBacks);
  if (!adj){ if (p_CFRelease) p_CFRelease(p); return -1; }
  /* full-screen area current -> []; a smaller area current -> [0] */
  if (index != 0) p_CFArrayAppendInt64(adj, 0);
  dseto(p, "adjacentViewAreas", adj);
  if (p_CFRelease) p_CFRelease(adj);           /* params retains it */

  rc = ship_cmd_i(session, "updateViewArea", p, index);
  logkv("cluster/va/cmd","index shipped",(u64)(u32)index,0);
  logkv("cluster/va/cmd","adjacent (0=[],1=[0])",(u64)(unsigned)(index == 0 ? 0 : 1),0);
  logkv("cluster/va/cmd","updateViewArea rc",(u64)(u32)rc,0);
  logline("cluster/va/cmd/why", why ? why : "?");
  if (p_CFRelease) p_CFRelease(p);
  /* The phone's verdict arrives asynchronously in cmd_completion(); do NOT
   * assume success here. */
  return rc;
}

static void cluster_send_appearance(void *session, int is_map, int mode, int setting)
{
  CFMutableDictionaryRef p;
  int rc;
  if (!session || !gate_active()) return;
  if (!g_cluster_uuid_str[0]){ logline("cluster/appear","skipped (no cluster uuid)"); return; }
  p = cmd_params_uuid();
  if (!p) return;
  dseti(p, "appearanceMode", (s64)mode);
  dseti(p, "appearanceSetting", (s64)setting);
  rc = ship_cmd(session, is_map ? "mapAppearanceUpdate" : "uiAppearanceUpdate", p);
  logkv("cluster/appear","target (0=ui 1=map)",(u64)(u32)(is_map ? 1 : 0),0);
  logkv("cluster/appear","appearanceMode",(u64)(u32)mode,0);
  logkv("cluster/appear","appearanceSetting",(u64)(u32)setting,0);
  logkv("cluster/appear","rc",(u64)(u32)rc,0);
  if (p_CFRelease) p_CFRelease(p);
}
/* One-shot, at first IDR, when armed. */
static void cluster_send_appearance_armed(void *session)
{
  if (!env_on("MIB3_SHIM_APPEARANCE",0)) return;
  { const char *t = getenv("MIB3_SHIM_APPTARGET");
    int is_map = (t && (t[0]=='m'||t[0]=='M')) ? 1 : 0;
    int mode = (int)env_num("MIB3_SHIM_APPMODE", 0);
    int set  = (int)env_num("MIB3_SHIM_APPSETTING", 0);
    cluster_send_appearance(session, is_map, mode, set); }
}

#define ZOOM_Q 16
static volatile int g_zoom_q[ZOOM_Q];
static volatile int g_zoom_qw, g_zoom_qr, g_zoom_qdrop;
static volatile int g_zoom_started;

/* returns 1 queued, 0 dropped (full) */
static int zoom_push(int dir)
{
  int w = g_zoom_qw, n = (w + 1) % ZOOM_Q;
  if (n == g_zoom_qr){ g_zoom_qdrop++; return 0; }     /* full: drop the OLDEST */
  g_zoom_q[w] = dir; g_zoom_qw = n;
  return 1;
}
/* +1 = zoom in, -1 = zoom out, 0 = empty */
static int zoom_pop(void)
{
  int r = g_zoom_qr;
  if (r == g_zoom_qw) return 0;
  { int v = g_zoom_q[r]; g_zoom_qr = (r + 1) % ZOOM_Q; return v; }
}

/* Ship ONE changeMapZoomLevel for the cluster display.  zoomDirection is the
 * DashBoard wire form: 0 = in, anything else = out. */
static void cluster_send_zoom(void *session, int dir_in)
{
  if (!gate_active() || !session) return;
  if (!g_cluster_uuid_str[0]){ logline("cluster/zoom","skipped (no cluster uuid)"); return; }
  CFMutableDictionaryRef p = cmd_params_uuid();
  if (!p) return;
  dseti(p, "zoomDirection", (s64)(dir_in ? 0 : 1));
  { int rc = ship_cmd(session, "changeMapZoomLevel", p);
    logkv("cluster/zoom","dir (0=in 1=out)",(u64)(u32)(dir_in ? 0 : 1),0);
    logkv("cluster/zoom","changeMapZoomLevel rc",(u64)(u32)rc,0); }
  if (p_CFRelease) p_CFRelease(p);
}

/* The listener thread: accept wheel steps from mib3wheel, queue them.
 * Never sends anything itself (see the mailbox note above).  It runs for the
 * life of the process; a reboot is the undo. */

#define VA_Q 8
static volatile int g_va_q[VA_Q];
static volatile int g_va_qw, g_va_qr, g_va_qdrop;
#define VA_REQ_NEXT  (-2)
#define VA_REQ_PREV  (-3)
static int va_push(int idx)
{
  int w = g_va_qw, n = (w + 1) % VA_Q;
  if (n == g_va_qr){ g_va_qdrop++; return 0; }
  g_va_q[w] = idx; g_va_qw = n;
  return 1;
}
static int va_pop(void)
{
  int r = g_va_qr;
  if (r == g_va_qw) return -9999;
  { int v = g_va_q[r]; g_va_qr = (r + 1) % VA_Q; return v; }
}

/* ---- appearance queue (item 3) -------------------------------------------
 * packed int: (target<<24) | (mode<<12) | setting.  Same lifetime argument as
 * the zoom/va queues -- the listener never sends, the cluster thread does. */
#define AP_Q 4
static volatile int g_ap_q[AP_Q];
static volatile int g_ap_qw, g_ap_qr, g_ap_qdrop;
static int ap_push(int packed)
{
  int w = g_ap_qw, n = (w + 1) % AP_Q;
  if (n == g_ap_qr){ g_ap_qdrop++; return 0; }
  g_ap_q[w] = packed; g_ap_qw = n;
  return 1;
}
static void ctl_push_zoom(int dir)
{
  int d = dir;
  if (env_on("MIB3_SHIM_ZOOM_INVERT",0)) d = -d;
  if (zoom_push(d)) logkv("cluster/zoom","queued dir",(u64)(u32)(d > 0 ? 1 : 0),0);
  else logline("cluster/zoom","queue full -- step dropped");
}
/* case-insensitive equality of a NUL-free token */
static int tok_eq(const char *s, int n, const char *t)
{
  int i;
  for (i = 0; i < n; i++){
    char a = s[i], b = t[i];
    if (!b) return 0;
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if (a != b) return 0;
  }
  return t[n] == 0;
}
static void ctl_handle_line(const char *s, int n)
{
  int i = 0, dir = 0, sign = 0, num = 0, hasn = 0, isva = 0;
  if (n <= 0) return;
  /* --- appearance channel: "a <map|ui> <mode> <setting>" ------------------ */
  if (s[0] == 'a' || s[0] == 'A'){
    int target = 0, vals[2], nv = 0, seen = 0;
    i = 1; vals[0] = -1; vals[1] = -1;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i < n && (s[i] == 'm' || s[i] == 'M')){ target = 1; while (i < n && s[i] != ' ' && s[i] != '\t') i++; }
    else if (i < n && (s[i] == 'u' || s[i] == 'U')){ target = 0; while (i < n && s[i] != ' ' && s[i] != '\t') i++; }
    while (i < n && nv < 2){
      while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == ',')) i++;
      if (i >= n) break;
      if (s[i] < '0' || s[i] > '9'){ i++; continue; }
      { int v = 0; while (i < n && s[i] >= '0' && s[i] <= '9'){ v = v*10 + (s[i] - '0'); i++; } vals[nv++] = v; seen = 1; }
    }
    if (!seen){ logline("cluster/appear/req","no mode/setting -- ignored"); return; }
    if (vals[1] < 0) vals[1] = 0;
    { int packed = ((target & 0xff) << 24) | ((vals[0] & 0xfff) << 12) | (vals[1] & 0xfff);
      if (ap_push(packed)) logkv("cluster/appear/req","queued (target<<24|mode<<12|setting)",(u64)(u32)packed,0);
      else logline("cluster/appear/req","queue full -- dropped"); }
    return;
  }
  /* --- view-area channel -------------------------------------------------- */
  if (s[0] == 'v' || s[0] == 'V'){ isva = 1; i = 1; if (n > 1 && (s[1]=='i'||s[1]=='I')) i = 4; }
  else if (tok_eq(s, n, "next") || tok_eq(s, n, "prev")){ isva = 1; i = 0; }
  if (isva){
    if (tok_eq(s, n, "next")){ if (va_push(VA_REQ_NEXT)) logline("cluster/va/req","next"); else logline("cluster/va/req","queue full"); return; }
    if (tok_eq(s, n, "prev")){ if (va_push(VA_REQ_PREV)) logline("cluster/va/req","prev"); else logline("cluster/va/req","queue full"); return; }
    for (; i < n; i++){
      char c = s[i];
      if (c == ' ' || c == '\t') continue;
      if (c >= '0' && c <= '9'){ num = num * 10 + (c - '0'); hasn = 1; continue; }
      logkv("cluster/va/req","ignored byte",(u64)(unsigned)(c & 0xff),0);
    }
    if (hasn){ if (va_push(num)) logkv("cluster/va/req","set index",(u64)(u32)num,0); else logline("cluster/va/req","queue full"); }
    else logline("cluster/va/req","no index and no next/prev -- ignored");
    return;
  }
  /* --- zoom channel ------------------------------------------------------- */
  for (; i < n; i++){
    char c = s[i];
    if (c == ' ' || c == '\t') continue;
    if (c == 'i' || c == 'I'){ dir = 1;  continue; }
    if (c == 'o' || c == 'O'){ dir = -1; continue; }
    if (c == '+'){ if (!sign) sign = 1; continue; }
    if (c == '-'){ sign = -1; continue; }
    if (c >= '0' && c <= '9'){ hasn = 1; continue; }   /* magnitude: always 1 step */
    logkv("cluster/zoom","ignored byte",(u64)(unsigned)(c & 0xff),0);
  }
  if (dir) ctl_push_zoom(dir);
  else if (sign) ctl_push_zoom(sign);
  else if (hasn) ctl_push_zoom(1);
  /* a bare "-" with nothing after it: ignored, as before */
}

static void *zoom_listen_thread(void *arg)
{
  extern int socket(int,int,int);
  extern int bind(int,const void*,unsigned int);
  extern int listen(int,int);
  extern int accept(int,void*,unsigned int*);
  extern int unlink(const char*);
  extern long read(int,void*,unsigned long);
  extern int close(int);
  const char *path = (const char*)arg;
  struct sun { unsigned short family; char p[108]; };
  struct sun sa;
  int fd, conn;
  logline("cluster/zoom","listener starting");
  unlink(path);
  fd = socket(1 /*AF_UNIX*/, 1 /*SOCK_STREAM*/, 0);
  if (fd < 0){ logline("cluster/zoom","socket() failed"); return 0; }
  { unsigned char *q = (unsigned char*)&sa;
    memset(q, 0, sizeof(sa));
    sa.family = 1;
    { unsigned long n = 0; while (path[n] && n < sizeof(sa.p)-1){ sa.p[n] = path[n]; n++; } }
  }
  if (bind(fd, &sa, (unsigned int)sizeof(sa)) != 0){
    logline("cluster/zoom","bind failed"); close(fd); return 0;
  }
  if (listen(fd, 4) != 0){ logline("cluster/zoom","listen failed"); close(fd); return 0; }
  logline("cluster/zoom/listen", path);

  {
    struct { int fd; char lb[64]; int ln; } cl[8];
    int i;
    for (i = 0; i < 8; i++){ cl[i].fd = -1; cl[i].ln = 0; }
    for (;;){
      struct { int fd; short events; short revents; } pfd[9];
      int n = 1, ci[9];
      extern int poll(void*, unsigned long, int);
      pfd[0].fd = fd; pfd[0].events = 1; pfd[0].revents = 0; ci[0] = -1;
      for (i = 0; i < 8; i++) if (cl[i].fd >= 0){
        pfd[n].fd = cl[i].fd; pfd[n].events = 1; pfd[n].revents = 0; ci[n] = i; n++;
      }
      if (poll(pfd, (unsigned long)n, -1) < 0) continue;
      if (pfd[0].revents & 1){
        conn = accept(fd, 0, 0);
        if (conn >= 0){
          int slot = -1;
          for (i = 0; i < 8; i++) if (cl[i].fd < 0){ slot = i; break; }
          if (slot >= 0){
            cl[slot].fd = conn; cl[slot].ln = 0;
            logkv("cluster/zoom","peer fd",(u64)(u32)conn,0);
          } else close(conn);                 /* table full: drop this client */
        }
      }
      for (i = 1; i < n; i++) if (pfd[i].revents & 1){
        int j = ci[i];
        char buf[64]; long r, k;
        if (cl[j].fd < 0) continue;
        r = read(cl[j].fd, buf, sizeof(buf));
        if (r <= 0){
          /* Peer gone: flush the last UNTERMINATED line once, then close.  A
           * line that never got its '\n' must still be acted on, but exactly
           * once -- not re-flushed on a later read. */
          if (cl[j].ln > 0){ ctl_handle_line(cl[j].lb, cl[j].ln); cl[j].ln = 0; }
          logline("cluster/zoom","peer gone");
          close(cl[j].fd); cl[j].fd = -1; cl[j].ln = 0;
          continue;
        }
        for (k = 0; k < r; k++){
          char c = buf[k];
          if (c == '\n' || c == '\r'){
            if (cl[j].ln > 0){ ctl_handle_line(cl[j].lb, cl[j].ln); cl[j].ln = 0; }
            continue;
          }
          if (cl[j].ln < (int)sizeof(cl[j].lb) - 1) cl[j].lb[cl[j].ln++] = c;
          else { ctl_handle_line(cl[j].lb, cl[j].ln); cl[j].ln = 0; }  /* full: flush, keep going */
        }
        /* NO end-of-read flush.  It is what made a token split across two reads
         * ("next" then "\n", which mib3ctl sends as TWO write()s) dispatch TWICE:
         * once as a partial at end-of-read, once when the terminator arrived.
         * Newline-only (plus flush-on-disconnect and flush-on-full) is the
         * correct, single-dispatch contract. */
      }
    }
  }
  return 0;   /* unreachable */
}

static int zoom_listen_start(void)
{
  static char path[128];
  void *th = 0;
  const char *p;
  if (g_zoom_started) return 0;                 /* idempotent: one listener per process */
  if (!env_on("MIB3_SHIM_ZOOM",1)){ logline("cluster/zoom","disabled (MIB3_SHIM_ZOOM=0)"); return 0; }
  if (!p_pthreadCreate){ logline("cluster/zoom","no pthread -- disabled"); return 0; }
  p = ZOOM_SOCKET;
  { unsigned long n = 0; while (p[n] && n < sizeof(path)-1){ path[n] = p[n]; n++; } path[n] = 0; }
  if (p_pthreadCreate(&th, 0, zoom_listen_thread, path) != 0){
    logline("cluster/zoom","pthread_create failed"); return -1;
  }
  g_zoom_started = 1;
  return 0;
}

static int cluster_zoom_pump(void *session, int max)
{
  int k, sent = 0;
  void *s = session ? session : g_cmd_session;
  if (max <= 0) max = 4;
  for (k = 0; k < max; k++){
    int d = zoom_pop();
    if (!d) break;
    cluster_send_zoom(s, d > 0);
    sent++;
  }
  if (g_zoom_qdrop){ logkv("cluster/zoom","dropped total",(u64)g_zoom_qdrop,0); g_zoom_qdrop = 0; }
  return sent;
}

/* Drain up to `max` queued view-area requests and ship updateViewArea on
 * `session` (0 -> g_cmd_session).  Production calls this from the cluster thread
 * next to the zoom pump, so that the command is issued on the thread that owns a
 * valid session (same lifetime argument as the ZOOM block).  Returns the number
 * of commands actually shipped. */
static int cluster_viewarea_pump(void *session, int max)
{
  int k, sent = 0;
  void *s = session ? session : g_cmd_session;
  if (max <= 0) max = 1;
  for (k = 0; k < max; k++){
    int r = va_pop();
    int idx;
    if (r == -9999) break;
    if (r == VA_REQ_NEXT)      idx = (g_va_current + 1) % va_count();
    else if (r == VA_REQ_PREV) idx = (g_va_current + va_count() - 1) % va_count();
    else                       idx = r;
    if (cluster_send_viewarea(s, idx, 250, "inbox") == 0) sent++;
  }
  if (g_va_qdrop){ logkv("cluster/va/req","dropped total",(u64)g_va_qdrop,0); g_va_qdrop = 0; }
  return sent;
}
/* Drain queued appearance updates for the cluster thread. */
static int cluster_appear_pump(void *session, int max)
{
  int k, sent = 0;
  void *s = session ? session : g_cmd_session;
  if (max <= 0) max = 1;
  for (k = 0; k < max; k++){
    int r = g_ap_qr, packed;
    if (r == g_ap_qw) break;
    packed = g_ap_q[r]; g_ap_qr = (r + 1) % AP_Q;
    cluster_send_appearance(s, (packed >> 24) & 0xff, (packed >> 12) & 0xfff, packed & 0xfff);
    sent++;
  }
  if (g_ap_qdrop){ logkv("cluster/appear/req","dropped total",(u64)g_ap_qdrop,0); g_ap_qdrop = 0; }
  return sent;
}

/* ---- AVCC <-> Annex-B ------------------------------------------------------
 * opcode-1 bodies are unencrypted avcC record configs; opcode-0 bodies are
 * AVCC access units (u32-be length-prefixed NALs at lengthSize ls).  The
 * decoder side (Cinemo/OMX) wants Annex-B start codes; this is the same
 * conversion a live-proven stock head unit performs. */

/* avcC -> Annex-B SPS/PPS.  Returns the lengthSize (1..4), 0 = unusable. */
static unsigned avcc_config_to_annexb(const unsigned char *a, unsigned len,
                                      unsigned char *out, unsigned cap, unsigned *outlen)
{
  unsigned i = 6, o = 0, group, n, count; unsigned char ls;
  *outlen = 0;
  if (!a || !out || len < 7 || a[0] != 1) return 0;
  ls = (unsigned char)((a[4] & 3) + 1);
  count = a[5] & 31;
  for (group = 0; group < 2; group++){
    if (!count) return 0;
    for (n = 0; n < count; n++){
      unsigned size;
      if (len - i < 2) return 0;
      size = ((unsigned)a[i] << 8) | a[i+1]; i += 2;
      if (!size || size > len - i || cap - o < 4 || size > cap - o - 4) return 0;
      if (size < (group ? 4u : 6u) || (a[i] & 0x9f) != 7 + group || !(a[i] & 0x60)) return 0;
      out[o] = out[o+1] = out[o+2] = 0; out[o+3] = 1;
      memcpy(out + o + 4, a + i, size);
      o += 4 + size; i += size;
    }
    if (group == 0){ if (i == len) return 0; count = a[i++]; }
  }
  *outlen = o;
  return ls;
}
/* whole AVCC access unit -> classify; when ls==4 rewrite the length prefixes
 * into Annex-B start codes IN PLACE (no copy).  Returns 0 ok, -1 malformed.
 * *is_idr set when any NAL is type 5 (IDR). */
static int avcc_prepare(unsigned char *p, unsigned long len, unsigned char ls, int *is_idr)
{
  unsigned long i = 0, total = 0; int key = 0;
  *is_idr = 0;
  if (!p || !len || len > (8u<<20) || ls < 1 || ls > 4) return -1;
  while (len - i >= ls){
    unsigned long n = 0, k, prefix = i;
    for (k = 0; k < ls; k++) n = (n << 8) | p[i+k];
    i += ls;
    if (!n || n > len - i || n > (8u<<20) - 4 || total > (8u<<20) - 4 - n) return -1;
    if ((p[i] & 31u) == 5u) key = 1;
    if (ls == 4){ p[prefix]=0; p[prefix+1]=0; p[prefix+2]=0; p[prefix+3]=1; }
    total += 4 + n; i += n;
  }
  if (i != len) return -1;
  *is_idr = key;
  return 0;
}

/* per-setup context: the servicing thread reads ONLY this, never a shared
 * global that a later setup could overwrite (that was the UAF/corruption path). */
typedef struct {
  void *screen; int lsock; int lsockgen; void *session; int flags; void *stream;
  unsigned char key[32]; int keylen; int cipher; long counter;   /* B: stream crypto */
  long night; int aes_inited;
} cl_ctx;

static volatile int g_lsock = -1;
static volatile int g_lsock_gen = 0;

static volatile unsigned cl_thread_gen = 0;

static void *cluster_thread(void *arg){
  extern long read(int, void*, unsigned long);
  cl_ctx *c = (cl_ctx*)arg;
  unsigned cl_my_gen = ++cl_thread_gen;
  int connfd = -1;
  logline("cluster/thread","started (self-contained receiver)");
  if (!c) return 0;
  extern int accept(int, void*, unsigned int*);
  logkv("cluster/thread","listening fd",(u64)(u32)c->lsock,0);
  logline("cluster/thread","waiting for the phone to connect");

  while (c->lsock >= 0 && connfd < 0){
    struct pollfd { int fd; short events; short revents; } pfd;
    extern int poll(void*, unsigned long, int);
    pfd.fd = c->lsock; pfd.events = 1 /*POLLIN*/; pfd.revents = 0;
    { int pr = poll(&pfd, 1, 250);
      if (g_lsock_gen != c->lsockgen){ logline("cluster/thread","listener superseded -- abandoning it"); break; }
      if (pr < 0) continue;
      if (pr > 0 && (pfd.revents & 1)) connfd = accept(c->lsock, 0, 0);
      /* POLLNVAL/HUP means the listener went away under us. */
      if (pr > 0 && (pfd.revents & ~1) && connfd < 0) break;
    }
  }
  logkv("cluster/thread","conn fd",(u64)(u32)connfd,0);
  if (connfd >= 0){
    if (p_close){ p_close(c->lsock); }
    if (g_lsock_gen == c->lsockgen){ g_lsock = -1; g_lsock_gen++; }
    c->lsock = -1;
    logline("cluster/thread","stream connected");
    u64 kf_base = g_kf_reqs, last_edge = 0;
    g_kf_seen_ms = g_kf_req_ms = g_au_last_ms = g_showui_retry_ms = 0;
    g_bind_pending = g_gap_resume = 0;
    g_night_applied = -2;
    helper_connect();

    cluster_send_forcekeyframe(c->session, "stream-start");
    cluster_send_showui(c->session, "stream-connected");
    cluster_send_nightmode(c->session);
    /* Arm the delayed re-activation after the initial scene request. */
    { long d = (long)env_num("MIB3_SHIM_SHOWUI_MS", 1800);
      g_showui_retry_ms = (d > 0) ? (mono_ms() + (u64)d) : 0;
      if (d > 0) logkv("cluster/cmd","showUI re-activation in ms",(u64)d,0); }
    u64 flag_base = g_flag_changes;
    {
      unsigned char hdr[128];
      unsigned char *rbuf = 0; unsigned long rcap = 0;
      unsigned char cxbuf[512];
      long frames = 0, configs = 0, others = 0, idrs = 0;
      int stop = 0, first_idr_sent = 0;
      unsigned char cfg[4096], ls = 4;
      unsigned cfglen = 0;
      logkv("cluster/thread","cipher",(u64)(u32)c->cipher,0);
      while (!stop){
        long got = 0, n;
        /* Steering-wheel zoom steps queued by the listener thread: ship them
         * HERE, on the thread that owns a valid session (see the ZOOM block).
         * At most 4 per iteration so a burst cannot starve the video path. */
        { int z = cluster_zoom_pump(c->session, 4);
          if (z > 0) logkv("cluster/zoom","steps shipped",(u64)(u32)z,0); }
        /* View-area switches queued by the same inbox (view/next/prev). */
        cluster_viewarea_pump(c->session, 1);
        /* Appearance updates queued by the same inbox ("a map|ui mode setting"). */
        cluster_appear_pump(c->session, 1);

        if (g_gap_resume){
          u64 edge_now = mono_ms();
          g_gap_resume = 0;
          if (edge_now - last_edge > 1000){
            last_edge = edge_now;
            if (g_kf_seen_ms != g_au_last_ms)
              cluster_send_forcekeyframe(c->session, "scene-edge");
            cluster_send_showui(c->session, "scene-edge");
          }
        }
        /* 128-byte screen header (bodySize u32 LE @0, opcode @4) */
        while (got < 128){
          /* A bind notification wakes this wait even on a static map. */
          if (got == 0 && !cluster_wait_frame(connfd, c->session, 100)) continue;
          n = read(connfd, hdr + got, 128 - got); if (n <= 0){ logkv("cluster/thread","hdr read ended (0=EOF,1=err)",(u64)(n==0?0:1),0); logkv("cluster/thread","  bytes got",(u64)got,0); stop = 1; break; } got += n; }
        if (stop) break;
        {
          unsigned bs = (unsigned)(unsigned char)hdr[0] | ((unsigned)(unsigned char)hdr[1] << 8) |
                        ((unsigned)(unsigned char)hdr[2] << 16) | ((unsigned)(unsigned char)hdr[3] << 24);
          unsigned op = (unsigned char)hdr[4];
          if (bs > (8u << 20)){ logkv("cluster/thread","bad bodySize",(u64)bs,0); break; }
          /* grow the body buffer to the frame size (the OLD code read into a
           * static 64 KiB array -> any IDR > 64 KiB overran static memory) */
          if (bs > rcap){
            if (p_malloc){
              unsigned long newsz = rcap ? rcap : 65536;
              while (newsz < bs) newsz <<= 1;
              unsigned char *nb2 = (unsigned char*)p_malloc(newsz);
              if (!nb2){ logline("cluster/thread","body alloc failed"); break; }
              memcpy(nb2, rbuf, rcap);
              if (p_free && rbuf) p_free(rbuf);
              rbuf = nb2; rcap = newsz;
            } else { logline("cluster/thread","no malloc"); break; }
          }
          got = 0;
          while (got < (long)bs){ n = read(connfd, rbuf + got, (long)bs - got); if (n <= 0){ logkv("cluster/thread","body read ended (0=EOF,1=err)",(u64)(n==0?0:1),0); logkv("cluster/thread","  bodySize",(u64)bs,0); logkv("cluster/thread","  bytes got",(u64)got,0); stop = 1; break; } got += n; }
          if (stop) break;
          if (op == 1){
            /* codec config: UNENCRYPTED avcC (the phone also attaches
             * screen-state flags -- hdr[6] -- which we log) */
            configs++;
            logkv("cluster/thread","codec-config body",(u64)bs,0);
            logkv("cluster/thread","config flags",(u64)(unsigned)hdr[6],0);
            night_flag_update(hdr[6], "cluster/thread");   /* phone signal for night */
            { float w = 0, h = 0;   /* sender's encoded size @ hdr+16/+20 */
              unsigned char *pw = (unsigned char*)&w, *ph = (unsigned char*)&h;
              int k;
              for (k = 0; k < 4; k++){ pw[k] = hdr[16+k]; ph[k] = hdr[20+k]; }
              logkv("cluster/thread","encoded size w",(u64)(u32)(w>0?((unsigned)(w+0.5f)):0),0);
              logkv("cluster/thread","encoded size h",(u64)(u32)(h>0?((unsigned)(h+0.5f)):0),0); }
            cfglen = 0;
            if (bs){
              unsigned nls = avcc_config_to_annexb(rbuf, bs, cfg, sizeof(cfg), &cfglen);
              if (nls){
                ls = (unsigned char)nls;
                logkv("cluster/thread","avcC -> Annex-B SPS/PPS bytes",(u64)cfglen,0);
                logkv("cluster/thread","NAL lengthSize",(u64)(unsigned)ls,0);
              } else logline("cluster/thread","invalid avcC; awaiting configuration"); }
          }
          else if (op == 0){

            long pl = 0; int dec_ok = 0;
            if (c->cipher == 2 && p_cx_init && p_cx_aad && p_cx_dec){
              if (bs >= 16){
                unsigned char nonce8[8]; int k; unsigned long long ctr = (unsigned long long)c->counter;
                for (k = 0; k < 8; k++) nonce8[k] = (unsigned char)(ctr >> (k * 8));
                p_cx_init(cxbuf, c->key, nonce8);
                p_cx_aad(cxbuf, hdr, 128);
                { long dn = p_cx_dec(cxbuf, rbuf, (long)bs - 16, rbuf);   /* in place, tag excluded */
                  int okflag = -1; long vm = 0;
                  if (p_cx_ver) vm = p_cx_ver(cxbuf, rbuf + dn, rbuf + (long)bs - 16, &okflag);
                  if (okflag == 0 && dn + vm == (long)bs - 16){ pl = (long)bs - 16; dec_ok = 1; }
                  else { logkv("cluster/thread","chacha verify FAILED ok",(u64)(u32)okflag,0);
                         logkv("cluster/thread","  dn",(u64)(u64)dn,0); logkv("cluster/thread","  vm",(u64)(u64)vm,0); }
                }
              } else logline("cluster/thread","chacha: body < 16 (no tag) -- dropped");
            } else if (c->cipher == 1 && p_ctr_init && p_ctr_upd){
              if (!c->aes_inited){        /* ONE init: the keystream persists across frames */
                p_ctr_init(cxbuf, c->key, c->key + 16);
                c->aes_inited = 1;
              }
              p_ctr_upd(cxbuf, rbuf, (long)bs, rbuf); pl = (long)bs; dec_ok = 1;
            } else { pl = (long)bs; dec_ok = (c->cipher == 0); }  /* no key: pass-through (diagnosis only) */
            c->counter++; frames++;
            if (dec_ok && pl > 0){
              int is_idr = 0;
              if (!cfglen) continue;
              if (avcc_prepare(rbuf, (unsigned long)pl, ls, &is_idr) == 0){
                { u64 aunow = mono_ms();
                  if (g_au_last_ms && aunow - g_au_last_ms > 800) g_gap_resume = 1;
                  g_au_last_ms = aunow; }
                if (is_idr){
                  idrs++;
                  g_kf_seen_ms = g_au_last_ms;
                  if (!first_idr_sent){
                    first_idr_sent = 1;
                    logkv("cluster/thread","FIRST IDR at frame",(u64)frames,0);
                    /* Activate the scene without restarting the encoder again. */
                    cluster_send_showui(c->session, "first-IDR");
                    cluster_send_nightmode(c->session);
                    cluster_send_appearance_armed(c->session);   /* no-op unless MIB3_SHIM_APPEARANCE=1 */
                  }
                }

                if (helper_feed(cfg, cfglen, 0) == 0 && helper_feed(rbuf, (unsigned long)pl, 0) == 0){
                  g_au_fed++;
                  if (is_idr) g_bind_pending = 0;
                  else cluster_delta_recovery(c->session);
                }
              } else logline("cluster/thread","malformed AU (avcc_prepare) -- dropped");
            }
            if ((frames & 0x3f) == 1){
              char hs[40]; int k; const char *H = "0123456789abcdef";
              unsigned lim = (bs < 16) ? (unsigned)bs : 16u;
              for (k = 0; k < (int)lim; k++){ unsigned char cc = (unsigned char)rbuf[k]; hs[k*2]=H[cc>>4]; hs[k*2+1]=H[cc&15]; }
              hs[lim*2] = 0;
              logkv("cluster/thread","frame",(u64)frames,0);
              logkv("cluster/thread","body",(u64)bs,0);
              logkv("cluster/thread","plain",(u64)pl,0);
              logline("cluster/thread/plain-head", hs);   /* want 00000001 (Annex-B NAL) */

              logkv("cluster/thread","hb ms",mono_ms(),0);
              logkv("cluster/thread","helper sent total (RECORDS; ~2/AU)",(u64)hlp_sent,0);
              logkv("cluster/thread","helper AUs total",g_au_fed,0);
              logkv("cluster/thread","helper dropped total",(u64)hlp_drop,0);
            }
          } else {
            others++;
          }
        }
      }
      logkv("cluster/thread","frames total",(u64)frames,0);
      logkv("cluster/thread","idrs total",(u64)idrs,0);
      logkv("cluster/thread","keyframe requests this session",g_kf_reqs - kf_base,0);
      logkv("cluster/thread","config-flag changes this session",g_flag_changes - flag_base,0);
      logkv("cluster/thread","idr refresh target ms",env_num("MIB3_SHIM_IDR_MS",KEYFRAME_INTERVAL_MS),0);
      logkv("cluster/thread","configs",(u64)configs,0);
      logkv("cluster/thread","other-opcodes",(u64)others,0);
      if (p_free && rbuf) p_free(rbuf);
      logline("cluster/thread","stream closed");

      if (cl_thread_gen == cl_my_gen)
        { helper_close(); logline("cluster/thread","helper socket closed (EOF for the decoder)"); }
      else
        logline("cluster/thread","a newer cluster thread owns the helper socket -- not closing it");
    }
    if (p_close) p_close(connfd);
  } else {
    logline("cluster/thread","accept failed or none");
  }
  logline("cluster/thread","exit");
  if (p_free) p_free(c);
  return 0;
}

static int own_listen(int *out_port, int *out_gen){
  extern int socket(int, int, int);
  extern int setsockopt(int, int, int, const void*, unsigned int);
  extern int bind(int, const void*, unsigned int);
  extern int listen(int, int);
  extern int getsockname(int, void*, unsigned int*);
  extern int close(int);
  struct in6 { unsigned char b[16]; };
  struct sa6 { unsigned short family, port; unsigned int flow; struct in6 addr; unsigned int scope; };
  int fd, one = 1;
  struct sa6 sa, got; unsigned int glen = sizeof(got);
  /* port chain: explicit knob -> 5000 (fw-allowlisted, stock-observed free) ->
   * 6031 (MHI3-native alt; fw-DROPPED, needs cluster_port_fw.sh) -> ephemeral
   * (fw-DROPPED, needs cluster_port_fw.sh).  Log every attempt so the log
   * shows exactly which link of the chain won. */
  unsigned long chain[4]; int nc = 0;
  { char *pe = getenv("MIB3_SHIM_PORT");
    unsigned long pv = 0;
    if (pe && pe[0] >= '0' && pe[0] <= '9'){ while (*pe >= '0' && *pe <= '9'){ pv = pv*10 + (*pe - '0'); pe++; } }
    if (pv) chain[nc++] = pv; }
  chain[nc++] = 5000;
  chain[nc++] = 6031;
  chain[nc++] = 0;   /* ephemeral */
  /* SUPERSEDE THE PREVIOUS LISTENER FIRST: a listener left over from an earlier
   * type-111 SETUP holds 5000, SO_REUSEADDR does not permit a second live
   * listener, and the bind would fall through to the firewall-dropped 6031.
   * Closing it here also unsticks the old thread's poll. */
  if (g_lsock >= 0){
    int old = g_lsock; g_lsock = -1; g_lsock_gen++; close(old);
    logkv("cluster/listen","superseded old listener fd",(u64)(u32)old,0);
    logkv("cluster/listen","new listener generation",(u64)(u32)g_lsock_gen,0);
  }
  fd = socket(10 /*AF_INET6*/, 1 /*SOCK_STREAM*/, 0);
  if (fd < 0) return -1;
  setsockopt(fd, 1 /*SOL_SOCKET*/, 2 /*SO_REUSEADDR*/, &one, sizeof(one));
  { int zero = 0;
    int r = setsockopt(fd, 41 /*IPPROTO_IPV6*/, 26 /*IPV6_V6ONLY*/, &zero, sizeof(zero));
    logkv("cluster/listen","IPV6_V6ONLY=0 rc",(u64)(u32)r,0); }
  memset(&sa, 0, sizeof(sa));
  sa.family = 10;
  { int ci; int bound = 0;
    for (ci = 0; ci < nc && !bound; ci++){
      unsigned long pt = chain[ci];
      sa.port = (unsigned short)((pt << 8) | (pt >> 8));   /* network byte order */
      if (bind(fd, &sa, sizeof(sa)) == 0) bound = 1;
      logkv("cluster/listen","try port",(u64)pt,0);
      if (!bound) logkv("cluster/listen","bind failed port",(u64)pt,0);
    }
    if (!bound){ close(fd); return -1; }
  }
  if (listen(fd, 8) != 0){ close(fd); return -1; }
  g_lsock = fd;                 /* we own it until a newer SETUP supersedes it */
  g_lsock_gen++;
  if (out_gen) *out_gen = g_lsock_gen;
  *out_port = 0;
  if (getsockname(fd, &got, &glen) == 0){
    *out_port = (int)(((got.port & 0xff) << 8) | (got.port >> 8));   /* ntohs */
    logkv("cluster/listen","bound family",(u64)(u32)got.family,0);
    logkv("cluster/listen","bound port",(u64)(u32)(*out_port),0);
    { const char *fw = (*out_port == 5000 || *out_port == 5001) ? "FW-ALLOWED (ncm0 5000:5001)"
                      : (*out_port == 6030 || *out_port == 7000) ? "FW-ALLOWED but stock-owned"
                      : "FW-DROPPED (needs live_kit/cluster_port_fw.sh)";
      logline("cluster/listen/fw", fw); }
  }
  return fd;
}

/* Set up a second screen for a type-111 stream dict and append
 * {type:111, dataPort} to response["streams"].  Returns 0 on success. */
static int cluster_setup(void *session, void *streamDict, void *response){
  if (!session || !streamDict || !response){ logline("cluster","bad args"); return -1; }
  /* SELF-CONTAINED RECEIVER -- no stock ScreenStream.  A stock alt screen binds the
   * MAIN display and starts a second in-dio OMX decoder on this unit: black main
   * screen + decoder crash.  So we own the listener and service the stream
   * ourselves; nothing here touches the unit's screen/stream machinery. */
  long connID = (long)dgeti64k((CFDictionaryRef)streamDict, "streamConnectionID", 0);
  logkv("cluster","streamConnectionID",(u64)connID,0);

  /* Stream key: mirror stock _ScreenSetup (libAirPlay case 0x6e) --
   * AES when session+0x478==0, else chacha via the unit's FUN_001163d8.
   * AES: 16-byte key at [0..16) + 16-byte IV at [16..32). */
  unsigned char skey[32]; int keylen = 0, cipher = 0;
  memset(skey, 0, 32);
  if (*(void**)((char*)session + 0x478) == 0){
    if (p_DeriveAES){ p_DeriveAES((char*)session + 0x268, 0x10, connID, skey, skey + 16);
                      keylen = 16; cipher = 1; logline("cluster","key: AES-CTR"); }
    else logline("cluster","no AES derive");
  } else {
    fn_chachaDerive ch = g_libap_base ? (fn_chachaDerive)(g_libap_base + CHACHA_DERIVE_RVA) : 0;
    if (ch && ch((char*)session + 0x478, connID, 0, 0, skey) == 0){
      keylen = 32; cipher = 2; logline("cluster","key: chacha20-poly1305"); }
    else logline("cluster","chacha derive failed");
  }

  int port = 0, lgen = 0, lsock = own_listen(&port, &lgen);
  if (lsock < 0){ logline("cluster","own listener failed"); goto fail_sock; }
  logkv("cluster","dataPort",(u64)(u32)port,0);

  /* append {type:111, dataPort:port} to response["streams"].  Mirrors the unit's
   * _AddResponseStream (which CFReleases the array after inserting it). */
  if (p_CFDictionaryCreateMutable && p_CFDictionarySetInt64 && p_CFArrayAppendValue &&
      p_CFDictionaryGetValue && p_CFDictionarySetValue && p_kCFLDictKeyCB && p_kCFLDictValCB){
    CFMutableDictionaryRef desc = p_CFDictionaryCreateMutable(0,0,p_kCFLDictKeyCB,p_kCFLDictValCB);
    if (desc){
      dseti(desc, "type", MIB3_CLUSTER_TYPE);
      dseti(desc, "dataPort", (s64)port);
      /* A paired/authenticated receiver also echoes the request's
       * streamConnectionID in the response descriptor.  Our stock 110 descriptor
       * proves it is not REQUIRED on this unit (stock sends only {type,dataPort}
       * and the phone connects), so this is a belt knob: MIB3_SHIM_CONNID=1. */
      if (env_on("MIB3_SHIM_CONNID",0) && connID)
        dseti(desc, "streamConnectionID", connID);
      CFMutableArrayRef streams = 0;
      { CFStringRef ks = sstr("streams");
        if (ks){ streams = (CFMutableArrayRef)p_CFDictionaryGetValue((CFDictionaryRef)response, ks);
                 if (p_CFRelease) p_CFRelease(ks); } }
      int created = 0;
      if (!streams){
        fn_CFArrayCreateMutable mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
        if (mka && p_kCFTypeArrayCallBacks){
          streams = mka(0,0,p_kCFTypeArrayCallBacks);
          if (streams){ dseto((CFMutableDictionaryRef)response, "streams", streams); created = 1; }
        }
      }
      if (streams) p_CFArrayAppendValue(streams, desc);
      /* dump exactly what the response's streams array now holds */
      if (streams && p_CFArrayGetCount && p_CFArrayGetValueAtIndex && p_CFGetTypeID && p_CFDictionaryGetTypeID){
        CFIndex j, m = p_CFArrayGetCount(streams);
        logkv("cluster","response streams count",(u64)(u32)m,0);
        for (j = 0; j < m; j++){
          void *e = (void*)p_CFArrayGetValueAtIndex(streams, j);
          if (e && p_CFGetTypeID(e) == p_CFDictionaryGetTypeID()){
            s64 et = dgeti64k((CFDictionaryRef)e, "type", -1);
            s64 ep = dgeti64k((CFDictionaryRef)e, "dataPort", -1);
            logkv("cluster","  stream type",(u64)et,0);
            logkv("cluster","  stream dataPort",(u64)ep,0);
          }
        }
      }
      if (p_CFRelease) p_CFRelease(desc);         /* array retains it */
      if (created && p_CFRelease) p_CFRelease(streams); /* dict retains it */
      logline("cluster","response entry {type:111,dataPort} appended");
    }
  }

  /* spawn the servicing thread with its OWN heap context (no shared mutable
   * state a later setup could clobber -> no cross-thread UAF/corruption). */
  if (!p_malloc || !p_pthreadCreate){
    logline("cluster","no malloc/pthread -> cannot service stream");
    goto fail_sock;
  }
  cl_ctx *c = (cl_ctx*)p_malloc(sizeof(cl_ctx));
  if (!c){ logline("cluster","ctx alloc failed"); goto fail_sock; }
  c->screen = 0; c->lsock = lsock; c->lsockgen = lgen; c->session = session; c->stream = 0;
  memcpy(c->key, skey, 32);
  c->keylen = keylen; c->cipher = cipher; c->counter = 0;
  c->night = g_night_mode; c->aes_inited = 0;
  g_cmd_session = session;   /* the command target once the stream connects */
  g_cmd_gen++;               /* invalidate completions from the previous SETUP */
  /* the wheel->CarPlay zoom path: one listener per process, started here so it
   * outlives per-connection cluster threads.
   * It only QUEUES steps; the cluster thread ships them (no session lifetime
   * contract is added). */
  (void)zoom_listen_start();
  {
    char *cfg = (char*)(*(void**)((char*)session + 0x10));
    c->flags = cfg ? *(int*)(cfg + 0xac) : 0;
  }
  void *th = 0;
  if (p_pthreadCreate(&th, 0, cluster_thread, c) != 0){
    logline("cluster","pthread_create failed");
    if (p_free) p_free(c);
    goto fail_sock;
  }
  return 0;

fail_sock:
  if (g_lsock >= 0 && g_lsock == lsock){ g_lsock = -1; g_lsock_gen++; }
  if (p_close && lsock >= 0) p_close(lsock);
  return -1;
}

__attribute__((visibility("default")))
int AirPlayInfoArrayAddScreenDisplay(CFMutableArrayRef *inArray,
                                     CFStringRef uuid,
                                     int features,
                                     int primaryInputDevice,
                                     int maxFPS,
                                     int widthPixels,
                                     int heightPixels,
                                     int widthPhysical,
                                     int heightPhysical)
{
  logline("AddScreenDisplay","ENTERED");  /* before resolve(): resolve() may fail */
  resolve();
  logline("AddScreenDisplay","CALL");
  log_uuid("AddScreenDisplay/uuid", uuid);
  logkv("AddScreenDisplay","features",(u64)(u32)features,1);
  logkv("AddScreenDisplay","primaryInputDevice",(u64)(u32)primaryInputDevice,1);
  logkv("AddScreenDisplay","maxFPS",(u64)(u32)maxFPS,0);
  logkv("AddScreenDisplay","widthPixels",(u64)(u32)widthPixels,0);
  logkv("AddScreenDisplay","heightPixels",(u64)(u32)heightPixels,0);
  logkv("AddScreenDisplay","widthPhysical",(u64)(u32)widthPhysical,0);
  logkv("AddScreenDisplay","heightPhysical",(u64)(u32)heightPhysical,0);

  if (!real_AddScreenDisplay) { logline("AddScreenDisplay","no real fn!"); return -1; }

  /* 1) the original main-screen call, exactly as LG would */
  int rc = real_AddScreenDisplay(inArray, uuid, features, primaryInputDevice,
                                 maxFPS, widthPixels, heightPixels, widthPhysical, heightPhysical);

  g_cluster_advertised = 0;
  if (rc == 0 && load_display()) {
    if (array_has_cluster(inArray)) {
      g_cluster_advertised = 1;   /* present this session -> keep the claim consistent */
      logline("AddScreenDisplay","cluster already in displays -- no re-add");
    } else {
    char *cu_env = getenv("MIB3_SHIM_CUUID");
    const char *cu_s = (cu_env && cu_env[0]) ? cu_env : "4d494233-0000-4000-8000-000000000001";
    /* remember the EXACT cluster uuid string: the /info advert and the
     * showUI/forceKeyFrame/setNightMode command params must name the SAME display */
    { unsigned long n = 0; while (cu_s[n] && n < sizeof(g_cluster_uuid_str)-1){ g_cluster_uuid_str[n] = cu_s[n]; n++; }
      g_cluster_uuid_str[n] = 0; }
    CFStringRef cu = p_CFStringCreateWithCString ? p_CFStringCreateWithCString(0,cu_s,K128) : 0;
    geom_t gm;
    int cw, chp, cwph, chph, cfps;
    cluster_geom(&gm);
    cw   = gm.w;
    chp  = gm.h;
    cwph = gm.phy_w;      /* real PHYSICAL size in mm, NOT the pixel size */
    chph = gm.phy_h;
    cfps = 30;
    logline("AddScreenDisplay","ADDING cluster display");
    log_uuid("AddScreenDisplay/cluster-uuid", cu);
    logkv("AddScreenDisplay","cluster widthPixels",(u64)(u32)cw,0);
    logkv("AddScreenDisplay","cluster heightPixels",(u64)(u32)chp,0);
    logkv("AddScreenDisplay","cluster maxFPS",(u64)(u32)cfps,0);
    /* the advertised PHYSICAL size and the DENSITY it implies.  The density is
     * the number that changes when only the pixels are scaled -- it was never
     * logged before, so "the phone sees 222 dpi at 2x" was invisible. */
    logkv("AddScreenDisplay","cluster widthPhysical",(u64)(u32)cwph,0);
    logkv("AddScreenDisplay","cluster heightPhysical",(u64)(u32)chph,0);
    logkv("AddScreenDisplay","cluster px per mm (milli)",(u64)(u32)geom_density_milli(&gm),0);
    logkv("AddScreenDisplay","cluster scale pct",(u64)(u32)env_num("MIB3_SHIM_SCALE",100),0);
    logkv("AddScreenDisplay","cluster scale physical",(u64)(u32)env_on("MIB3_SHIM_SCALE_PHY",0),0);
    /* cluster features/inputDevice: one working receiver config uses 0/0;
     * another uses features=0x0A, primaryInputDevice=3. Env-tunable. */
    int cfeat  = (int)env_num("MIB3_SHIM_CFEAT", 0x0A);  /* HIGH_FIDELITY_TOUCH|KNOBS = 0x0A */
    int cindev = (int)env_num("MIB3_SHIM_CINDEV", 0);
    /* cwph/chph came from cluster_geom() above (geometry + mm + density live in
     * ONE place now -- reading MIB3_SHIM_CWPHY again here is what let the two
     * diverge during the 2x experiment). */
    int rc2 = real_AddScreenDisplay(inArray, cu, cfeat, cindev, cfps, cw, chp, cwph, chph);
    logkv("AddScreenDisplay","cluster rc",(u64)(u32)rc2,0);
    if (rc2 == 0){ add_cluster_fields(inArray); g_cluster_advertised = 1; }
    logkv("AddScreenDisplay","cluster_advertised",(u64)(u32)g_cluster_advertised,0);
    if (env_on("MIB3_SHIM_CFSHOW",0) && p_CFShow && inArray && *inArray) { logline("AddScreenDisplay","CFShow(displays) ->"); p_CFShow(*inArray); }
    }
  }
  return rc;
}

/* ==========================================================================
 * The session-setup seam.
 * ========================================================================*/
__attribute__((visibility("default")))
int AirPlayReceiverSessionSetup(void *session, void *request, void **responseOut, int a4)
{
  logline("SessionSetup","ENTERED");       /* before resolve(): resolve() may fail */
  resolve();
  logline("SessionSetup","CALL");
  logkv("SessionSetup","session",(u64)session,1);
  logkv("SessionSetup","request",(u64)request,1);
  logkv("SessionSetup","responseOut",(u64)responseOut,1);

  int ret = 0, handled111 = 0;
  if (real_SessionSetup){
    CFMutableDictionaryRef control = standard_setup(request);
    ret = real_SessionSetup(session, control ? control : request, responseOut, a4);
    if (control) p_CFRelease(control);
  }
  logkv("SessionSetup","real ret",(u64)(u32)ret,1);

  if (responseOut && *responseOut){
    logline("SessionSetup","response dict:");
    if (env_on("MIB3_SHIM_CFSHOW",0) && p_CFShow) p_CFShow(*responseOut);
  }

  if (env_on("MIB3_SHIM_ADD",1) && gate_active() && session && request && responseOut && *responseOut &&
      p_CFDictionaryGetValue && p_CFArrayGetCount && p_CFArrayGetValueAtIndex){
    CFTypeRef rv = dgetk((CFDictionaryRef)request, "streams");
    int isarr = 0;
    if (rv){
      isarr = 1;
      if (p_CFGetTypeID && p_CFArrayGetTypeID) isarr = (p_CFGetTypeID(rv) == p_CFArrayGetTypeID());
    }
    if (rv && isarr){
      CFArrayRef reqStreams = (CFArrayRef)rv;
      CFIndex n = p_CFArrayGetCount(reqStreams), i;
      logkv("SessionSetup","request streams",(u64)n,0);
      for (i = 0; i < n; i++){
        void *sd = (void*)p_CFArrayGetValueAtIndex(reqStreams, i);
        if (!sd) continue;
        if (p_CFGetTypeID && p_CFDictionaryGetTypeID && p_CFGetTypeID(sd) != p_CFDictionaryGetTypeID()) continue;
        s64 t = dgeti64k((CFDictionaryRef)sd, "type", 0);
        if ((int)t == MIB3_CLUSTER_TYPE){
          logline("SessionSetup","type-111 stream -> cluster_setup");
          if (cluster_setup(session, sd, *responseOut) == 0) handled111 = 1;
        }
      }
    }
  }

  if (env_on("MIB3_SHIM_ENABLEDFEAT",1) && gate_active() && g_cluster_advertised &&
      responseOut && *responseOut && p_CFDictionarySetValue &&
      p_CFStringCreateWithCString && p_kCFTypeArrayCallBacks &&
      p_CFDictionaryGetValue && session && request) {
    /* control SETUP iff the request carries the "features" proposal key */
    void *kfeat = dgetk((CFDictionaryRef)request, "features");
    int is_control_setup = (kfeat != 0);
    if (is_control_setup){
      /* log the phone's proposal: the exact set this phone would negotiate --
       * the diagnostic the old builds never had */
      if (p_CFArrayGetCount && p_CFArrayGetValueAtIndex && p_CFGetTypeID &&
          p_CFArrayGetTypeID && p_CFStringGetTypeID && p_CFStringGetCString &&
          kfeat && p_CFGetTypeID(kfeat) == p_CFArrayGetTypeID()){
        CFIndex j, m = p_CFArrayGetCount((CFArrayRef)kfeat);
        char list[320]; unsigned long lw = 0;
        for (j = 0; j < m && j < 24; j++){
          void *e = (void*)p_CFArrayGetValueAtIndex((CFArrayRef)kfeat, j);
          char tmp[48]; tmp[0] = 0;
          if (e && p_CFGetTypeID(e) == p_CFStringGetTypeID() &&
              p_CFStringGetCString((CFStringRef)e, tmp, sizeof(tmp), K128)){
            const char *sp = " "; const char *pp = sp;
            unsigned long tl = 0; while (tmp[tl]) tl++;
            unsigned long pl = 0; while (pp[pl]) pl++;
            unsigned long k;
            for (k = 0; k < pl && lw + k + tl + 2 < sizeof(list); k++) list[lw+k] = pp[k];
            lw += pl;
            for (k = 0; k < tl && lw + k + 1 < sizeof(list); k++) list[lw+k] = tmp[k];
            lw += tl;
            list[lw] = 0;
          }
        }
        logkv("SessionSetup","phone proposes n",(u64)(u32)m,0);
        logline("SessionSetup/phone-proposes", list);
      }
      CFStringRef k = p_CFStringCreateWithCString(0,"enabledFeatures",K128);
      if (k && (!p_CFDictionaryGetValue(*responseOut,k))) {
        /* build a mutable array seeded with any existing accepted strings
         * (usually none on this unit: stock writes no response enabledFeatures),
         * then add ONLY the two contracts this shim implements */
        fn_CFArrayCreateMutable mka = (fn_CFArrayCreateMutable)R("CFArrayCreateMutable");
        CFMutableArrayRef arr = mka ? mka(0,0,p_kCFTypeArrayCallBacks) : 0;
        const char *feats[4]; int nf = 0;
        if (env_on("MIB3_SHIM_EF_IAPCHANNEL",0)) feats[nf++] = "iAPChannel";
        feats[nf++] = "viewAreas";
        feats[nf++] = "altScreen";
        int i;
        if (arr){
          CFTypeRef cur = p_CFDictionaryGetValue(*responseOut, k);
          (void)cur;   /* absent by the check above; kept for clarity */
          for (i=0;i<nf;i++){
            CFStringRef f = p_CFStringCreateWithCString(0,feats[i],K128);
            if (f){ p_CFArrayAppendValue(arr, f); if (p_CFRelease) p_CFRelease(f); } /* array retains */
          }
          p_CFDictionarySetValue(*responseOut, k, arr);
          if (p_CFRelease) p_CFRelease(arr);      /* dict retained it */
          logline("SessionSetup","injected enabledFeatures (control SETUP only)");
          logkv("SessionSetup","enabledFeatures n",(u64)nf,0);
          if (env_on("MIB3_SHIM_CFSHOW",0) && p_CFShow) p_CFShow(*responseOut);
        } else {
          logline("SessionSetup","enabledFeatures array alloc failed");
        }
        if (p_CFRelease) p_CFRelease(k);        /* dict retained it */
      } else {
        logline("SessionSetup","enabledFeatures already present");
        if (p_CFRelease && k) p_CFRelease(k);   /* not stored -> release our +1 */
      }
    } else {
      logline("SessionSetup","stream/media SETUP -- enabledFeatures NOT injected (scoped)");
    }
  } else if (env_on("MIB3_SHIM_ENABLEDFEAT",1) && gate_active() && !g_cluster_advertised) {
    /* the cluster was NOT advertised this process: claim nothing (consistency). */
    logline("SessionSetup","altScreen not claimed (cluster not advertised)");
  }
  if (handled111 && ret != 0){ logkv("SessionSetup","forcing ret 0 (real was)",(u64)(u32)ret,0); ret = 0; }
  return ret;      /* the seam ABI returns int (setup status); propagate stock's result */
}

__attribute__((visibility("default")))
void *AirPlayCopyServerInfo(void *a0, void *a1, void *a2)
{
  resolve();
  /* count every /info the phone asks for: the documented flow has a SECOND /info
   * (the follow-up GetInfo carrying altScreenURLs) before the 111 stream. */
  { static int info_calls = 0; info_calls++; logkv("CopyServerInfo","CALL #",(u64)info_calls,0); }
  void *info = 0;
  if (real_CopyServerInfo)
    info = real_CopyServerInfo(a0, a1, a2);
  else
    logline("CopyServerInfo","no real fn!");
  if (info && env_on("MIB3_SHIM_INFO",1) && gate_active()){
    int done = info_complete((CFMutableDictionaryRef)info);
    if (done && env_on("MIB3_SHIM_ENABLEDFEAT",1) && p_kCFLBooleanFalse)
      dseto((CFMutableDictionaryRef)info,"keepAliveLowPower",*(void**)p_kCFLBooleanFalse);
    g_info_completed = done;
    /* judge the advert we are about to serialise: one malformed display entry
     * costs the whole session, and the 2x experiment proved the log alone does
     * not show it (see THE ADVERT SELF-CHECK). */
    if (done && env_on("MIB3_SHIM_INFOCHECK",1)) info_check((CFMutableDictionaryRef)info);
  }
  return info;
}
