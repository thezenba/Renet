#include "purr/net.h"
#include "purr/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Minimal host shim for the non-networking helpers referenced by PurrNet
 * Cheetah's platform networking layer (rooms.c, purrlay.c, udp.c, fetch.c, http.c).
 */

void *purr_alloc(size_t size)
{
    void *p = malloc(size ? size : 1u);
    if (!p) abort();
    return p;
}

void *purr_alloc_zeroed(size_t count, size_t size)
{
    void *p = calloc(count ? count : 1u, size ? size : 1u);
    if (!p) abort();
    return p;
}

void *purr_realloc(void *ptr, size_t old_size, size_t size)
{
    (void)old_size;
    void *p = realloc(ptr, size ? size : 1u);
    if (!p) abort();
    return p;
}

bool purr_hidden(void)
{
    return false;
}

bool purr_address_equal(const purr_address a, const purr_address b)
{
    return a.kind == b.kind && a.host == b.host && a.port == b.port;
}

static bool parse_number(const char **p, const uint32_t max, uint32_t *out)
{
    uint32_t v = 0;
    const char *s = *p;
    if (*s < '0' || *s > '9') return false;
    while (*s >= '0' && *s <= '9') {
        v = v * 10u + (uint32_t)(*s - '0');
        if (v > max) return false;
        s++;
    }
    *p = s;
    *out = v;
    return true;
}

bool purr_address_parse(const char *text, const uint16_t default_port, purr_address *out)
{
    if (!text || !out) return false;
    const char *p = text;
    uint32_t host = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t part = 0;
        if (!parse_number(&p, 255, &part)) return false;
        host = (host << 8) | part;
        if (i < 3 && *p++ != '.') return false;
    }
    uint32_t port = default_port;
    if (*p == ':') {
        p++;
        if (!parse_number(&p, 65535, &port)) return false;
    }
    if (*p != '\0') return false;
    *out = (purr_address){PURR_ADDRESS_IPV4, host, (uint16_t)port};
    return true;
}

void purr_address_format(const purr_address a, char *out, const size_t size)
{
    if (!out || size == 0) return;
    if (a.kind == PURR_ADDRESS_IPV4) {
        snprintf(out, size, "%u.%u.%u.%u:%u",
                 (unsigned)(a.host >> 24),
                 (unsigned)((a.host >> 16) & 255u),
                 (unsigned)((a.host >> 8) & 255u),
                 (unsigned)(a.host & 255u),
                 (unsigned)a.port);
    } else if (a.kind == PURR_ADDRESS_LOOPBACK) {
        snprintf(out, size, "loopback %u", (unsigned)a.host);
    } else if (a.kind == PURR_ADDRESS_ROOM && (a.host & PURR_ROOM_CODE_BIT)) {
        char code[PURR_ROOM_CODE_LENGTH + 1];
        for (int i = 0; i < PURR_ROOM_CODE_LENGTH; i++) {
            code[i] = PURR_ROOM_CODE_LETTERS[(a.host >> (5 * (PURR_ROOM_CODE_LENGTH - 1 - i))) & 31u];
        }
        code[PURR_ROOM_CODE_LENGTH] = '\0';
        snprintf(out, size, "room %s, player %u", code, (unsigned)a.port);
    } else if (a.kind == PURR_ADDRESS_ROOM) {
        snprintf(out, size, "room player %u", (unsigned)a.port);
    } else if (a.kind == PURR_ADDRESS_NETWORK) {
        snprintf(out, size, "network %u:%u", (unsigned)a.host, (unsigned)a.port);
    } else {
        snprintf(out, size, "nowhere");
    }
}

