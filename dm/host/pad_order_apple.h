// The Mac launcher may compute this same fingerprint without passing the device serial to the host.
#pragma once
#include "pad_slots.h"
#include <CommonCrypto/CommonDigest.h>

static inline int pad_order_hash(char out[PAD_ORDER_HEX + 1], const char *transport, unsigned vid, unsigned pid, const char *serial) {
    if (!serial || !*serial) return 0;
    char input[512];
    int n = snprintf(input, sizeof input, "nxnative-pad-v1:%s:%04x:%04x:%s", transport, vid, pid, serial);
    if (n < 0 || (size_t)n >= sizeof input) return 0;
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(input, (CC_LONG)n, hash);
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof hash; i++) { out[2 * i] = hex[hash[i] >> 4]; out[2 * i + 1] = hex[hash[i] & 15]; }
    out[PAD_ORDER_HEX] = 0;
    return 1;
}
