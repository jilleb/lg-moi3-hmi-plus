#ifndef HMI_CARPLAY_HANDOVER_H
#define HMI_CARPLAY_HANDOVER_H

/*
 * Path B native cluster handover for MU1940.
 *
 * Ported from the working Path B control plane in
 * hmiplus-mu1940-carplay overlay/HMI+/system/cluster/src/control:
 *   - deliver_ctl.sh: handover_park / handover_back / nav_reattach and the
 *     RSI element validation/readback rules (Path B only; no Path A surface).
 *   - pathb_daemon.sh: discover_cluster_endpoint / detect_cluster_iface and
 *     port_free.
 *   - kit src/control/pathb/msport.py: multi-screen-server UDP source-port
 *     discovery.
 * Origin and field semantics credited to those donors.
 *
 * All RSI traffic is bounded HTTP/1.1 to localhost:49600 through glibc sockets
 * (no extra library or subprocess dependency).
 * Deadlines below are hard upper bounds for one call (healthy local RSI takes
 * tens of milliseconds; the bounds cover a wedged/unreachable RSI):
 *   - cluster_endpoint: <= MOI3_HANDOVER_ENDPOINT_DEADLINE_MS (2.5 s)
 *   - cluster_park:     <= MOI3_HANDOVER_PARK_DEADLINE_MS     (7.0 s)
 *   - cluster_restore:  <= MOI3_HANDOVER_RESTORE_DEADLINE_MS  (10.0 s)
 *   - cluster_port / cluster_port_free: local /proc reads only (no network).
 * Each individual RSI request is additionally capped at
 * MOI3_HANDOVER_RSI_TIMEOUT_MS (2.0 s) and is cut off at the action deadline.
 *
 * Return contract:
 *   cluster_endpoint: 0 on success (RSI answer, or MU1940 defaults with the
 *                     detected interface when RSI has no usable answer), -1
 *                     only for a null/overflowing out endpoint.
 *   cluster_port:     discovered UDP source port, or -1 if MS-S is absent,
 *                     owns no bound UDP socket, or the answer is ambiguous.
 *   cluster_park:     calls journal(port) after validating the native route and
 *                     log availability, before any mutation. Returns 0 only
 *                     for a journaled, detached/absent surface; -1 on failure.
 *   cluster_restore:  0 only for a verified native route AND a fresh MS-S
 *                     encoder confirmation. Keep the journal on -1.
 *   cluster_port_free: 1 only when /proc/net/udp{,6} was readable and the
 *                     port is absent; 0 when held, invalid, or unconfirmed.
 *
 * Bench seam environment variables (production defaults in parentheses):
 *   MOI3_HANDOVER_RSI       (127.0.0.1) RSI host; MIB3_DLV_RSI also accepted
 *   MOI3_HANDOVER_RSI_PORT  (49600)     RSI port; MIB3_DLV_DMP also accepted
 *   MOI3_HANDOVER_LOG_PORT  (54321)     MS-S live HTTP log
 *   MOI3_HANDOVER_PROC      (/proc)     procfs root for port/port_free/interface
 *   MOI3_HANDOVER_SYS       (/sys)      sysfs root for eth0.3/eth0.5 detection
 *   MOI3_HANDOVER_MSS       (/lge/app_ro/graphics/multi-display/multi-screen-server)
 *                                       fallback binary searched for %eth0.N
 * The library is stateless; concurrent calls use independent local sockets and
 * do not share mutable global state.
 */

struct endpoint {
    char dst[96];
    int port;
};

#ifndef MOI3_HANDOVER_RSI_TIMEOUT_MS
#define MOI3_HANDOVER_RSI_TIMEOUT_MS 2000
#endif
#ifndef MOI3_HANDOVER_ENDPOINT_DEADLINE_MS
#define MOI3_HANDOVER_ENDPOINT_DEADLINE_MS 2500
#endif
#ifndef MOI3_HANDOVER_PARK_DEADLINE_MS
#define MOI3_HANDOVER_PARK_DEADLINE_MS 7000
#endif
#ifndef MOI3_HANDOVER_RESTORE_DEADLINE_MS
#define MOI3_HANDOVER_RESTORE_DEADLINE_MS 10000
#endif

int cluster_endpoint(struct endpoint *out);
int cluster_port(void);
int cluster_park(int port, int (*journal)(int));
int cluster_restore(void);
int cluster_port_free(int port);

#endif
