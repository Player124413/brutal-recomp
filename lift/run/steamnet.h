/* The client of tools/steamserver.py: lobbies and P2P packets in place of Steam. Plain host code, no guest
   memory; imports_steam.c puts it behind the Steamworks interfaces. STEAMSERVER=host:port turns it on. */
#ifndef STEAMNET_H
#define STEAMNET_H
#include <stdint.h>

typedef struct {
    int callback;          /* Steam callback number, e.g. 513 LobbyCreated_t */
    uint64_t call;         /* API call handle if this is the result of a call, else 0 */
    int size;
    uint8_t data[64];      /* the callback structure, i386 packing (4) */
} SnEvent;

int sn_enabled(void);                  /* STEAMSERVER is set */
void sn_start(void);                   /* connect (once; retried when the link was lost) */
uint64_t sn_my_id(void);
const char *sn_my_name(void);

uint64_t sn_request_lobby_list(void);  /* each returns an API call handle; the result arrives as an event */
uint64_t sn_create_lobby(uint32_t type, uint32_t max_members);
uint64_t sn_join_lobby(uint64_t lobby);
void sn_leave_lobby(uint64_t lobby);
int sn_set_data(uint64_t lobby, const char *key, const char *value);   /* 1 if allowed (owner) */
int sn_delete_data(uint64_t lobby, const char *key);
int sn_get_data(uint64_t lobby, const char *key, char *out, int cap);  /* 1 if the key exists */
int sn_data_count(uint64_t lobby);
int sn_data_at(uint64_t lobby, int i, char *key, int kcap, char *value, int vcap);
void sn_request_data(uint64_t lobby);
int sn_set_member_limit(uint64_t lobby, uint32_t n);
int sn_member_limit(uint64_t lobby);
int sn_set_type(uint64_t lobby, uint32_t type);
int sn_set_joinable(uint64_t lobby, int joinable);
int sn_set_owner(uint64_t lobby, uint64_t owner);
uint64_t sn_owner(uint64_t lobby);
int sn_member_count(uint64_t lobby);
uint64_t sn_member_at(uint64_t lobby, int i);
uint64_t sn_lobby_at(int i);           /* from the last list */
int sn_invite(uint64_t lobby, uint64_t user);

int sn_send(uint64_t dst, const void *data, uint32_t size, int channel);
int sn_packet_size(int channel, uint32_t *size);  /* 1 if a packet waits on the channel */
int sn_read(int channel, void *dst, uint32_t cap, uint32_t *size, uint64_t *from);
int sn_next_event(SnEvent *e);         /* 1 if one was returned */
#endif
