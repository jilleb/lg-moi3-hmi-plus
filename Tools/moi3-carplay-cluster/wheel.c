/*
 * Translate steering wheel zoom input from RSI MapRenderer to CarPlay.
 *
 * NavigationSd.MapScale reaches the native renderer as relativeSteps on
 * /maprenderer/discreteInputs. Also track distancePerPixel per renderer via
 * /maprenderer/renderers. Poll alongside the WebSocket subscription because
 * some implementations update the scale without publishing a change event.
 *
 * Infer direction only when successive manual scales differ by a factor
 * greater than 1.15. Ignore automatic scaling and reset the baseline when
 * zoomMode changes. Send signed steps over AF_UNIX to the receiver, which
 * issues changeMapZoomLevel for the cluster display on the session thread.
 */
#include "carplay.h"
#include "rsi.h"
#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

typedef size_t usize;
typedef int64_t s64;

static void L(const char *tag, const char *msg){
  fprintf(stderr, "[wheel] %s: %s\n", tag, msg);
}

static void LV(const char *tag, s64 v){
  fprintf(stderr, "[wheel] %s=%lld\n", tag, (long long)v);
}

static int wfull(int fd, const void *buf, usize n){
  usize o = 0;
  while (o < n){ long r = write(fd, (const char*)buf + o, n - o); if (r <= 0) return 0; o += (usize)r; }
  return 1;
}

/* The factory libcurl predates WebSocket support. Keep the two RSI
 * subscriptions independent from the short-lived renderer GETs. */
static int ws_open(const char *host, int port, const char *path){
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_port = htons(port)};
  if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) return -1;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  struct timeval timeout = {.tv_sec = 5};
  if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) ||
      connect(fd, (struct sockaddr *)&sa, sizeof(sa))) goto fail;
  char req[640], resp[512];
  int n = snprintf(req, sizeof(req),
      "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
      "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n"
      "Sec-WebSocket-Protocol: rsi\r\n\r\n", path, host);
  if (n <= 0 || (size_t)n >= sizeof(req) || !wfull(fd, req, n)) goto fail;
  /* Do not consume the first frame if it arrives with the upgrade. */
  for (size_t used = 0; used < sizeof(resp)-1; ) {
    if (read(fd, resp + used, 1) != 1) break;
    ++used;
    if (used < 4 || memcmp(resp + used - 4, "\r\n\r\n", 4)) continue;
    resp[used] = 0;
    int status;
    if (sscanf(resp, "HTTP/%*d.%*d %d", &status) == 1 && status == 101) return fd;
    break;
  }
fail:
  close(fd);
  return -1;
}
static int rd_full(int fd, void *buf, usize n){
  usize o = 0;
  while (o < n){ long r = read(fd, (char*)buf + o, n - o); if (r <= 0) return 0; o += (usize)r; }
  return 1;
}
static int ws_send(int fd, int opcode, const void *payload, usize n){
  unsigned char h[8]; int hl;
  h[0] = (unsigned char)(0x80 | (opcode & 0x0f));          /* FIN + opcode */
  if (n < 126){ h[1] = (unsigned char)(0x80 | n); hl = 2; }
  else { h[1] = 0x80 | 126; h[2] = (unsigned char)((n >> 8) & 0xff); h[3] = (unsigned char)(n & 0xff); hl = 4; }
  { unsigned char mask[4]; int i; for (i = 0; i < 4; i++) mask[i] = (unsigned char)(0x5a + i);
    h[hl] = mask[0]; h[hl+1] = mask[1]; h[hl+2] = mask[2]; h[hl+3] = mask[3]; }
  if (!wfull(fd, h, (usize)(hl + 4))) return 0;
  /* client->server frames MUST be masked; write the masked payload in chunks */
  { unsigned char tmp[256]; usize off = 0;
    while (off < n){
      usize k = n - off; usize i;
      if (k > sizeof(tmp)) k = sizeof(tmp);
      for (i = 0; i < k; i++) tmp[i] = (unsigned char)(*((const unsigned char*)payload + off + i) ^ (unsigned char)(0x5a + (int)((off + i) & 3)));
      if (!wfull(fd, tmp, k)) return 0;
      off += k; } }
  return 1;
}
/* Read one message (assembling continuations).  Returns the payload length
 * (>=0), -1 on close/error.  Text/continuation payload is NUL-terminated. */
static long ws_read(int fd, char *out, usize cap){
  usize total = 0; int first = 1;
  for (;;){
    unsigned char h[2]; long plen; unsigned char opcode; int fin, masked;
    if (!rd_full(fd, h, 2)) return -1;
    fin = (h[0] >> 7) & 1; opcode = (unsigned char)(h[0] & 0x0f); masked = (h[1] >> 7) & 1;
    plen = h[1] & 0x7f;
    if (plen == 126){ unsigned char b[2]; if (!rd_full(fd, b, 2)) return -1; plen = ((long)b[0] << 8) | b[1]; }
    else if (plen == 127){ unsigned char b[8]; int i; plen = 0; if (!rd_full(fd, b, 8)) return -1;
      for (i = 0; i < 8; i++) plen = (plen << 8) | b[i]; }
    { unsigned char mk[4]; if (masked && !rd_full(fd, mk, 4)) return -1;
      if (masked){ /* server frames should not be masked; unmask defensively */
        long i;
        /* read into out then unmask */
        if (first && plen > 0 && (usize)plen <= cap - 1){ if (!rd_full(fd, out, (usize)plen)) return -1;
          for (i = 0; i < plen; i++) out[i] = (char)((unsigned char)out[i] ^ mk[i & 3]);
          total = (usize)plen; }
        else { unsigned char sink[256]; long left = plen; while (left > 0){ usize k = (usize)(left > (long)sizeof(sink) ? (long)sizeof(sink) : left);
            if (!rd_full(fd, sink, k)) return -1;
            left -= (long)k; } }
      }
      else if (plen > 0){
        if (total + (usize)plen < cap){
          if (!rd_full(fd, out + total, (usize)plen)) return -1;
          total += (usize)plen;
        } else { /* too big: drain */
          unsigned char sink[512]; long left = plen;
          while (left > 0){ usize k = (usize)(left > (long)sizeof(sink) ? (long)sizeof(sink) : left);
            if (!rd_full(fd, sink, k)) return -1;
            left -= (long)k; }
        }
      }
    }
    first = 0;
    if (opcode == 8){ return -1; }                                  /* close */
    if (opcode == 9){ ws_send(fd, 10, out, 0); continue; }           /* ping -> pong */
    if (opcode == 10) continue;                                      /* pong */
    if (fin){ out[total < cap ? total : cap - 1] = 0; return (long)total; }
  }
}

/* ---- the shim inbox (step emitter) ------------------------------------- */
static int g_sock = -2;              /* -2 = not tried, -1 = disabled/closed */
static const char *g_sockpath = ZOOM_SOCKET;
static void emit_close(void){ if (g_sock >= 0){ close(g_sock); } g_sock = -2; }
static int emit(int dir_in){
  struct sockaddr_un sa = {.sun_family = AF_UNIX};
  int tries;
  if (!g_sockpath || !g_sockpath[0]) return 0;
  if (strlen(g_sockpath) >= sizeof(sa.sun_path)) return 0;
  strcpy(sa.sun_path, g_sockpath);
  for (tries = 0; tries < 2; tries++){
    if (g_sock == -2){
      int fd = socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd < 0){ L("inbox", "socket() failed"); return 0; }
      if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0){
        LV("inbox.connect errno", errno);
        close(fd); return 0;
      }
      g_sock = fd;
      L("inbox", "connected");
    }
    if (g_sock >= 0){
      const char *m = dir_in ? "+1\n" : "-1\n";
      if (wfull(g_sock, m, 3)){ return 1; }
      emit_close();
    }
  }
  return 0;
}

/* ---- step policy: rate limit + last-value coalescing ------------------- */
static s64 g_last_emit_ms = 1;   /* 1, not 0: a zero clock must not look like "just emitted" */
static int g_pending_dir, g_pending_n, g_min_gap_ms = 60;
static int flush_pending(void){
  int k, sent = 0;
  if (!g_pending_n) return 0;
  { int d = g_pending_dir, n = g_pending_n;
    g_pending_n = 0;
    for (k = 0; k < n; k++) sent += emit(d > 0); }
  g_last_emit_ms = mono_ms();
  return sent;
}
/* Rate-limit successive steps. A direction reversal invalidates all queued
 * steps in the previous direction. */
static int step(int dir){
  s64 t = mono_ms();
  if (!dir) return 0;
  if (g_pending_n && (g_pending_dir != dir)) g_pending_n = 0;   /* drop unsent tail */
  g_pending_dir = dir;
  if (g_pending_n < 8) g_pending_n++;                            /* bounded intent */
  if (t - g_last_emit_ms >= g_min_gap_ms) return flush_pending();
  return 0;
}

/* ---- renderers tap state ---------------------------------------------- */
#define MAXR 8
static struct { char name[48]; s64 dpp; int have; int auto_mode; } g_r[MAXR];
static int g_nr;

/* Automatic and manual zoom use independent baselines. A mode transition alone
 * carries no direction. In manual mode a smaller distance per pixel means zoom
 * in. */
static int dpp_decide(s64 prev, int prev_auto, s64 now, int now_auto, int *dir){
  s64 hi, lo;
  if (dir) *dir = 0;
  if (prev <= 0 || now <= 0) return 0;
  if (prev_auto != now_auto) return 0;
  hi = prev * 115 / 100; lo = prev * 100 / 115;
  if (now <= hi && now >= lo) return 0;
  if (now_auto) return 0;
  if (dir) *dir = (now < prev) ? 1 : -1;      /* smaller m/px = zoomed in */
  return 1;
}

static int renderer_slot(const char *name){
  if (!name || !*name || strlen(name) >= sizeof(g_r[0].name)) return -1;
  for (int i = 0; i < g_nr; i++)
    if (!strcmp(g_r[i].name, name)) return i;
  if (g_nr == MAXR) return -1;
  strcpy(g_r[g_nr].name, name);
  return g_nr++;
}

static s64 renderer_scale(json_object *obj){
  json_object *value = member(obj, "distancePerPixel");
  if (!json_object_is_type(value, json_type_double) && !json_object_is_type(value, json_type_int)) return 0;
  double milli = json_object_get_double(value) * 1000;
  /* The step comparison multiplies this by 115. */
  return milli >= 1 && milli < INT64_MAX / 115 ? (s64)milli : 0;
}

/* Polling and WebSocket events share a baseline per renderer, so repeated
 * samples of the same scale cannot produce duplicate steps. */
static int tapb_element(json_object *obj, int invert, int *accepted, int *steps){
  s64 dpp = renderer_scale(obj);
  if (!dpp) return 0;
  int slot = renderer_slot(string_field(obj, "name"));
  if (slot < 0) return 0;
  const char *mode = string_field(obj, "zoomMode");
  int auto_mode = mode && !strcmp(mode, "auto"), emit_dir = 0, s;
  if (!g_r[slot].have){
    g_r[slot].dpp = dpp; g_r[slot].auto_mode = auto_mode; g_r[slot].have = 1;
    return 0;
  }
  if (g_r[slot].auto_mode != auto_mode){
    fprintf(stderr, "[wheel] tapB zoomMode edge %s renderer=%s baseline_milli=%lld\n",
            auto_mode ? "manual->auto" : "auto->manual", g_r[slot].name, (long long)dpp);
    g_r[slot].dpp = dpp; g_r[slot].auto_mode = auto_mode;
    return 0;
  }
  if (dpp_decide(g_r[slot].dpp, g_r[slot].auto_mode, dpp, auto_mode, &emit_dir)){
    int dir = emit_dir;
    if (invert) dir = -dir;
    fprintf(stderr, "[wheel] tapB renderer=%s dpp_milli=%lld\n", g_r[slot].name, (long long)dpp);
    if (accepted) (*accepted)++;
    g_r[slot].dpp = dpp;
    s = step(dir);
    if (steps) *steps += s;
    return 1;
  }
  if (auto_mode){
    s64 hi = g_r[slot].dpp * 115 / 100, lo = g_r[slot].dpp * 100 / 115;
    if (dpp > hi || dpp < lo) L("tapB", "dpp moved under zoomMode=auto -> ignored (speed zoom, not the wheel)");
  }
  g_r[slot].dpp = dpp;
  return 0;
}

/* Read the current scale even if the subscription has not delivered an event. */
static int poll_renderers(const char *host, int port, int invert, int *accepted, int *steps){
  json_object *root;
  if (rsi_request(host, port, "GET", "/maprenderer/renderers", NULL, mono_ms() + 4000, 65536, &root))
    return 0;
  json_object *arr = member(root, "data");
  int handled = 0;
  if (json_object_is_type(arr, json_type_array)){
    size_t count = json_object_array_length(arr);
    for (size_t k = 0; k < count && k < MAXR; ++k)
      handled += tapb_element(json_object_array_get_idx(arr, k), invert, accepted, steps);
  }
  json_object_put(root);
  return handled;
}

static void wheel_event(const char *payload, size_t len, int renderer, int invert,
                        int *accepted, int *steps){
  json_object *root = rsi_parse(payload, len);
  if (!root) return;
  json_object *event = member(root, "element");
  if (!event) event = member(root, "data");
  if (!event) event = root;
  if (renderer) {
    tapb_element(event, invert, accepted, steps);
  } else {
    json_object *v = member(event, "relativeSteps");
    if (json_object_is_type(v, json_type_int)){
      s64 rs = json_object_get_int64(v);
      if (rs) {
        int dir = rs > 0 ? 1 : -1;
        LV("tapA.relativeSteps", rs);
        ++*accepted;
        *steps += step(invert ? -dir : dir);
      }
    }
  }
  json_object_put(root);
}

/* ---- the watcher ------------------------------------------------------- */
struct tag { const char *path; int kind; int fd; s64 last_try_ms; };   /* kind 0 = discreteInputs, 1 = renderers */
#define WATCH_MAX 4

static int main_watch(const char *host, int port, int use_renderers, int dump, int invert, int once, int poll_ms)
{
  struct tag w[WATCH_MAX]; int nw = 0, i, steps = 0, accepted = 0;
  s64 next_poll = 0;
  static char payload[65536];
  w[nw].path = "/maprenderer/discreteInputs"; w[nw].kind = 0; w[nw].fd = -1; w[nw].last_try_ms = 0; nw++;
  if (use_renderers){ w[nw].path = "/maprenderer/renderers"; w[nw].kind = 1; w[nw].fd = -1; w[nw].last_try_ms = 0; nw++; }
  for (i = 0; i < nw; i++){
    w[i].fd = ws_open(host, port, w[i].path);
    w[i].last_try_ms = mono_ms();
    if (w[i].fd < 0) L("ws", w[i].path);
    else fprintf(stderr, "[wheel] ws: %s open\n", w[i].path);
  }
  { int any = 0; for (i = 0; i < nw; i++) if (w[i].fd >= 0) any = 1;
    if (!any) L("ws", "no RSI subscription opened yet -- retrying"); }
  for (;;){
    struct pollfd pf[WATCH_MAX]; int npf = 0, nready = 0, j;
    for (i = 0; i < nw; i++){
      if (w[i].fd < 0){
        /* reconnect, but never faster than every 2 s */
        s64 t = mono_ms();
        if (t - w[i].last_try_ms >= 2000){
          w[i].last_try_ms = t;
          w[i].fd = ws_open(host, port, w[i].path);
          if (w[i].fd >= 0) L("ws reconnected", w[i].path);
        }
        continue;
      }
      pf[npf].fd = w[i].fd; pf[npf].events = POLLIN; pf[npf].revents = 0;
      npf++;
    }
    nready = poll(pf, npf, 50);
    for (i = 0; i < nw && nready > 0; i++){
      long n; int ready = 0;
      if (w[i].fd < 0) continue;
      for (j = 0; j < npf; j++) if (pf[j].fd == w[i].fd && (pf[j].revents & (POLLIN|POLLERR|POLLHUP))) ready = 1;
      if (!ready) continue;
      n = ws_read(w[i].fd, payload, sizeof(payload));
      if (n < 0){ close(w[i].fd); w[i].fd = -1; w[i].last_try_ms = mono_ms(); L("ws", "closed -- will reconnect"); continue; }
      if (!n) continue;
      if (dump) dprintf(1, "EV %s %.*s\n", w[i].path, (int)n, payload);
      wheel_event(payload, (size_t)n, w[i].kind, invert, &accepted, &steps);
      if (once && accepted >= once) goto done;
    }
    {
      s64 t = mono_ms();
      if (use_renderers && poll_ms > 0 && t >= next_poll){
        next_poll = t + poll_ms;
        if (poll_renderers(host, port, invert, &accepted, &steps)){
          if (once && accepted >= once) goto done;
        }
      }
    }
    { /* pacing: flush a pending tail once the gap has elapsed */
      s64 t = mono_ms();
      if (g_pending_n && (t - g_last_emit_ms) >= g_min_gap_ms){ int s = flush_pending(); if (s) steps += s; }
    }
  }
done:
  fprintf(stderr, "[wheel] steps_emitted=%d steps_accepted=%d\n", steps, accepted);
  return 0;
}

/* ---- entry ------------------------------------------------------------- */
/* The supervisor runs this loop in a child for the lifetime of the active
 * cluster stream. Reconnect RSI subscriptions independently. */
int wheel_main(void)
{
  const char *host = "127.0.0.1";
  int port = 49500;
  int use_renderers = 1, dump = 1, invert = 0, once = 0, poll_ms = 250;
  g_sockpath = ZOOM_SOCKET;
  fprintf(stderr, "[wheel] rsi=%s:%d socket=%s\n", host, port, g_sockpath);
  return main_watch(host, port, use_renderers, dump, invert, once, poll_ms);
}
