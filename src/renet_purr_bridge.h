#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct renet_purr_addr {
    uint32_t kind;
    uint32_t host;
    uint16_t port;
} renet_purr_addr;

#define RENET_ADDR_ROOM 3u

typedef struct renet_purr_handle renet_purr_handle;

bool renet_purr_addr_equal(renet_purr_addr a, renet_purr_addr b);
void renet_purr_addr_format(renet_purr_addr a, char* out, size_t size);
bool renet_purr_resolve(const char* text, uint16_t default_port, renet_purr_addr* out);

void renet_purr_set_relay(const char* url);
void renet_purr_set_project_key(const char* key);
bool renet_purr_room_want(const char* code);
void renet_purr_room_code(char* out, size_t size);
bool renet_purr_room_failed(void);
const char* renet_purr_room_why(void);

renet_purr_handle* renet_purr_open_udp(uint16_t port);
renet_purr_handle* renet_purr_open_room_host(void);
renet_purr_handle* renet_purr_open_host_hybrid(uint16_t port);
renet_purr_handle* renet_purr_open_room_join(const char* code, renet_purr_addr* out_server);

void renet_purr_send(renet_purr_handle* h, renet_purr_addr to, const void* data, uint32_t size);
uint32_t renet_purr_receive(renet_purr_handle* h, renet_purr_addr* from, void* data, uint32_t capacity);
void renet_purr_end(renet_purr_handle* h);
void renet_purr_close(renet_purr_handle* h);

#ifdef __cplusplus
}
#endif
