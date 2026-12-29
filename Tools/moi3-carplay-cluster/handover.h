#ifndef HMI_CARPLAY_HANDOVER_H
#define HMI_CARPLAY_HANDOVER_H

/*
 * Native cluster routing and multi-screen-server (MS-S) port ownership.
 * All calls are synchronous. The caller owns the recovery journal.
 *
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
 *   cluster_endpoint: 0 for a live RSI destination, 1 when using multicast
 *                     defaults for missing address or port, -1 on error.
 *                     Defaults may start a monitor, not redirect a live one.
 *   cluster_port:     discovered UDP source port, or -1 if MS-S is absent,
 *                     owns no bound UDP socket, or the answer is ambiguous.
 *   cluster_park:     calls journal(owner) after validating the native route and
 *                     MS-S port ownership, before any mutation. Returns 0 only
 *                     for a journaled, detached/absent surface; -1 on failure.
 *   cluster_restore:  require a stable native route and socket. Only a new
 *                     MS-S instance may change ports. Keep the journal on -1.
 *   cluster_port_free: 1 only when /proc/net/udp{,6} was readable and the
 *                     port is absent; 0 when held, invalid, or unconfirmed.
 *
 * Endpoint and filesystem overrides (production defaults in parentheses):
 *   MOI3_HANDOVER_RSI       (127.0.0.1) RSI host; MIB3_DLV_RSI also accepted
 *   MOI3_HANDOVER_RSI_PORT  (49600)     RSI port; MIB3_DLV_DMP also accepted
 *   MOI3_HANDOVER_PROC      (/proc)     procfs root for port/port_free/interface
 *   MOI3_HANDOVER_SYS       (/sys)      sysfs root for eth0.3/eth0.5 detection
 *   MOI3_HANDOVER_MSS       (/lge/app_ro/graphics/multi-display/multi-screen-server)
 *                                       fallback binary searched for %eth0.N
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

struct native_owner {
    int port;
    long pid;
    unsigned long long started; /* /proc/<pid>/stat field 22, ticks since boot */
    char peer[38];             /* /proc/net/udp{,6} remote address and port */
};

int cluster_endpoint(struct endpoint *out);
int cluster_port(void);
int cluster_park(int port, int (*journal)(const struct native_owner *));
int cluster_restore(const struct native_owner *parked);
int cluster_port_free(int port);

#endif
