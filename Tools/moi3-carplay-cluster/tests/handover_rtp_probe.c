/* Exercise the production handoff against fixture procfs and RSI. */
#define MOI3_SHARE_WAIT_MS 250
#define MOI3_HANDOVER_RESTORE_DEADLINE_MS 1500
#include "handover.c"

static int journal_owner(const struct native_owner *owner)
{
    printf("journal %d %ld %llu %s\n", owner->port, owner->pid, owner->started, owner->peer);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    if (!strcmp(argv[1], "endpoint")) {
        struct endpoint endpoint;
        int result = cluster_endpoint(&endpoint);
        if (result < 0) return 2;
        printf("%s %s %d\n", result ? "fallback" : "live", endpoint.dst, endpoint.port);
        return 0;
    }
    if (!strcmp(argv[1], "park")) return cluster_park(49501, journal_owner) ? 1 : 0;
    struct native_owner owner = {
        .port = 49501, .pid = 314, .started = 510,
        .peer = "FF140000000000000000000000000204:A730",
    };
    if (!strcmp(argv[1], "legacy-restore")) {
        owner.pid = 0;
        owner.started = 0;
        owner.peer[0] = 0;
    } else if (strcmp(argv[1], "restore")) {
        return 2;
    }
    return cluster_restore(&owner) ? 1 : 0;
}
