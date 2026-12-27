#include "purr/net.h"
#include "purr/platform.h"
#include "embedded.h"
#include "renet_purr_bridge.h"

#include <stdlib.h>

_Static_assert(PURR_ADDRESS_ROOM == RENET_ADDR_ROOM, "room addr kind must match PURR_ADDRESS_ROOM");

struct renet_purr_handle {
    purr_transport t;
};

static inline purr_address to_purr_addr(renet_purr_addr a)
{
    purr_address p = {a.kind, a.host, a.port};
    return p;
}

static inline renet_purr_addr from_purr_addr(purr_address p)
{
    renet_purr_addr a = {p.kind, p.host, p.port};
    return a;
}

static renet_purr_handle* wrap_transport(purr_transport t)
{
    renet_purr_handle* h = (renet_purr_handle*)malloc(sizeof(renet_purr_handle));
    if (!h) {
        if (t.close) t.close(t.self);
        return NULL;
    }
    h->t = t;
    return h;
}

bool renet_purr_addr_equal(renet_purr_addr a, renet_purr_addr b)
{
    return purr_address_equal(to_purr_addr(a), to_purr_addr(b));
}

void renet_purr_addr_format(renet_purr_addr a, char* out, size_t size)
{
    purr_address_format(to_purr_addr(a), out, size);
}

bool renet_purr_resolve(const char* text, uint16_t default_port, renet_purr_addr* out)
{
    if (!out) return false;
    purr_address p = {0};
    if (!purr_platform_resolve(text, default_port, &p)) return false;
    *out = from_purr_addr(p);
    return true;
}

void renet_purr_set_relay(const char* url)
{
    purr_platform_set_relay(url);
}

void renet_purr_set_project_key(const char* key)
{
    purr_platform_set_project_key(key);
}

bool renet_purr_room_want(const char* code)
{
    return purr_platform_room_want(code);
}

void renet_purr_room_code(char* out, size_t size)
{
    purr_platform_room_code(out, size);
}

bool renet_purr_room_failed(void)
{
    return purr_platform_room_failed();
}

const char* renet_purr_room_why(void)
{
    return purr_platform_room_why();
}

renet_purr_handle* renet_purr_open_udp(uint16_t port)
{
    purr_transport t = {0};
    if (!purr_platform_udp_open(port, &t)) return NULL;
    return wrap_transport(t);
}

renet_purr_handle* renet_purr_open_room_host(void)
{
    purr_transport t = {0};
    if (!purr_platform_room_host(&t)) return NULL;
    return wrap_transport(t);
}

renet_purr_handle* renet_purr_open_host_hybrid(uint16_t port)
{
    purr_transport t = {0};
    if (!purr_platform_host_open(port, &t)) return NULL;
    return wrap_transport(t);
}

renet_purr_handle* renet_purr_open_room_join(const char* code, renet_purr_addr* out_server)
{
    purr_transport t = {0};
    purr_address server = {0};
    if (!purr_platform_room_join(code, &t, &server)) return NULL;
    if (out_server) *out_server = from_purr_addr(server);
    return wrap_transport(t);
}

void renet_purr_send(renet_purr_handle* h, renet_purr_addr to, const void* data, uint32_t size)
{
    if (!h || !h->t.send) return;
    h->t.send(h->t.self, to_purr_addr(to), data, size);
}

uint32_t renet_purr_receive(renet_purr_handle* h, renet_purr_addr* from, void* data, uint32_t capacity)
{
    if (!h || !h->t.receive) return 0;
    purr_address p = {0};
    uint32_t got = h->t.receive(h->t.self, &p, data, capacity);
    if (got > 0 && from) *from = from_purr_addr(p);
    return got;
}

void renet_purr_end(renet_purr_handle* h)
{
    if (!h || !h->t.end) return;
    h->t.end(h->t.self);
}

void renet_purr_close(renet_purr_handle* h)
{
    if (!h) return;
    if (h->t.close) h->t.close(h->t.self);
    free(h);
}
