// A bounded IPv4 discovery sweep. Addresses are in network byte order.
#pragma once
#include <arpa/inet.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

enum { DM_DISCOVERY_BATCH = 32, DM_DISCOVERY_TICK_MS = 8, DM_DISCOVERY_MAX_HOSTS = 4094, DM_DISCOVERY_PEERS = 16 };
typedef struct {
    uint32_t local, first, last, target, cursor;
    unsigned count, automatic;
    uint32_t peers[DM_DISCOVERY_PEERS]; unsigned npeers, at;   // addresses asked before the sweep (dm_net_discovery_peers)
} dm_net_discovery_plan;
// Darwin can report a negative ARP entry as EHOSTDOWN. These are destination
// failures, not permission/interface failures; skip that neighbor in a sweep.
static inline int dm_net_discovery_unreachable(int error) {
    return error==EHOSTUNREACH||error==ENETUNREACH||error==EHOSTDOWN;
}

// This takes a validated adapter snapshot, not a guessed address range. /31,
// /32, noncontiguous masks and networks broader than /20 are not discoverable.
static inline int dm_net_discovery_subnet(dm_net_discovery_plan *p, uint32_t address, uint32_t mask) {
    memset(p, 0, sizeof *p);
    uint32_t a = ntohl(address), m = ntohl(mask), hosts = ~m;
    if (!m || (hosts & (hosts + 1)) || hosts < 3 || hosts > DM_DISCOVERY_MAX_HOSTS + 1u ||
        !a || a >= 0xe0000000u || !(a & hosts) || (a & hosts) == hosts) return -1;
    p->local = a; p->first = (a & m) + 1; p->last = (a | hosts) - 1;
    p->cursor = p->first; p->count = hosts - 2; p->automatic = 1;
    return 0;
}
// Known peers come before the sweep, and alone when the subnet cannot be swept (dm_net_discovery_subnet left the plan zeroed).
static inline void dm_net_discovery_peers(dm_net_discovery_plan *p, const uint32_t *peers, size_t n) {
    if (!n) return;
    if (n > DM_DISCOVERY_PEERS) n = DM_DISCOVERY_PEERS;
    memcpy(p->peers, peers, n * sizeof *peers); p->npeers = (unsigned)n; p->at = 0; p->count += (unsigned)n;
    if (!p->automatic) { p->automatic = 1; p->cursor = 1; p->last = 0; }
}
static inline int dm_net_discovery_next(dm_net_discovery_plan *p, uint32_t *address) {
    if (!p->automatic) {
        if (p->cursor++) return 0;
        *address = p->target; return 1;
    }
    if (p->at < p->npeers) { *address = p->peers[p->at++]; return 1; }
    while (p->cursor <= p->last) {
        uint32_t a = p->cursor++; unsigned known = a == p->local;
        for (unsigned i = 0; i < p->npeers && !known; ++i) known = p->peers[i] == htonl(a);
        if (!known) { *address = htonl(a); return 1; }
    }
    return 0;
}
static inline unsigned dm_net_discovery_duration(const dm_net_discovery_plan *p) {
    return p->automatic ? ((p->count + DM_DISCOVERY_BATCH - 1) / DM_DISCOVERY_BATCH) * DM_DISCOVERY_TICK_MS : 0;
}
