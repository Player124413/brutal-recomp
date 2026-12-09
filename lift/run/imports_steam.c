/* Steamworks for the game. Every interface is an object whose methods return 0 unless they are written out
   here. With STEAMSERVER=host:port (see steamnet.c, tools/steamserver.py) ISteamMatchmaking lobbies and
   ISteamNetworking packets are real; TRACE shows which methods the game calls. The vtable positions are those
   of the Steamworks SDK the game was built with (checked against its call sites). */
#include <pthread.h>
#include <string.h>
#include "runtime.h"
#include "steamnet.h"

#include <stdlib.h>
static void method(Cpu *c) { c->a.e = 0; c->d.e = 0; }
static u64 id_arg(Cpu *c, int i) { return (u64)A(i) | (u64)A(i + 1) << 32; }
/* a CSteamID is returned through a hidden first argument, which the callee pops: "ret $4", the return
   address itself is popped by the caller of the handler */
static void ret_id(Cpu *c, u64 id) { wr64(A(0), id); c->a.e = A(0); c->sp.e += 4; }
/* text for the guest: a ring of buffers, valid until eight more calls */
static u32 text(const char *s) {
    enum { N = 8, SIZE = 8300 };
    static u32 buf[N]; static int next; static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    if (!buf[0]) for (int i = 0; i < N; i++) buf[i] = heap_alloc(SIZE, 16);
    u32 b = buf[next++ % N];
    pthread_mutex_unlock(&m);
    snprintf((char *)host_ptr(b), SIZE, "%s", s);
    return b;
}

/* ---- ISteamUser, ISteamFriends */
static void user_logged_on(Cpu *c) { c->a.e = sn_enabled(); }
static void get_steam_id(Cpu *c) { ret_id(c, sn_enabled() ? sn_my_id() : 0x0110000100000001ull); }
static void get_persona_name(Cpu *c) { c->a.e = text(sn_enabled() ? sn_my_name() : "Player"); }

/* ISteamFriends::ActivateGameOverlay(dialog): "LobbyInvite" is the game's Invite Friends button. There is no
   friends list: everybody on the server who is not in a lobby gets the invitation, and joins at once. */
static void friends_overlay(Cpu *c) {
    if (P(1) && !strcmp(S(1), "LobbyInvite")) {
        extern uint64_t sn_current_lobby(void);
        uint64_t lobby = sn_current_lobby();
        if (lobby) sn_invite(lobby, 0);
    }
}

/* ---- ISteamMatchmaking */
static void mm_request_lobby_list(Cpu *c) { RET64(sn_request_lobby_list()); }
static void mm_get_lobby_by_index(Cpu *c) { ret_id(c, sn_lobby_at(A(2))); }
static void mm_create_lobby(Cpu *c) { RET64(sn_create_lobby(A(1), A(2))); }
static void mm_join_lobby(Cpu *c) { RET64(sn_join_lobby(id_arg(c, 1))); }
static void mm_leave_lobby(Cpu *c) { sn_leave_lobby(id_arg(c, 1)); }
static void mm_invite(Cpu *c) { RET(sn_invite(id_arg(c, 1), id_arg(c, 3))); }
static void mm_num_members(Cpu *c) { RET(sn_member_count(id_arg(c, 1))); }
static void mm_member_by_index(Cpu *c) { ret_id(c, sn_member_at(id_arg(c, 2), A(4))); }
static void mm_get_data(Cpu *c) {
    static char v[8300];
    sn_get_data(id_arg(c, 1), S(3), v, sizeof v);
    RET(text(v));
}
static void mm_set_data(Cpu *c) { RET(sn_set_data(id_arg(c, 1), S(3), S(4))); }
static void mm_data_count(Cpu *c) { RET(sn_data_count(id_arg(c, 1))); }
static void mm_data_by_index(Cpu *c) { /* lobby, i, char *key, int keysize, char *value, int valuesize */
    u32 kcap = A(5), vcap = A(7);
    char *key = malloc(kcap + 1), *val = malloc(vcap + 1);
    int ok = sn_data_at(id_arg(c, 1), A(3), key, kcap, val, vcap);
    if (ok) { snprintf(S(4), kcap, "%s", key); snprintf(S(6), vcap, "%s", val); }
    free(key); free(val);
    RET(ok);
}
static void mm_delete_data(Cpu *c) { RET(sn_delete_data(id_arg(c, 1), S(3))); }
static void mm_request_data(Cpu *c) { sn_request_data(id_arg(c, 1)); RET(sn_enabled()); }
static void mm_set_limit(Cpu *c) { RET(sn_set_member_limit(id_arg(c, 1), A(3))); }
static void mm_get_limit(Cpu *c) { RET(sn_member_limit(id_arg(c, 1))); }
static void mm_set_type(Cpu *c) { RET(sn_set_type(id_arg(c, 1), A(3))); }
static void mm_set_joinable(Cpu *c) { RET(sn_set_joinable(id_arg(c, 1), A(3) & 0xff)); }
static void mm_get_owner(Cpu *c) { ret_id(c, sn_owner(id_arg(c, 2))); }
static void mm_set_owner(Cpu *c) { RET(sn_set_owner(id_arg(c, 1), id_arg(c, 3))); }
static const Import matchmaking[] = {
    [4] = mm_request_lobby_list, [12] = mm_get_lobby_by_index, [13] = mm_create_lobby, [14] = mm_join_lobby,
    [15] = mm_leave_lobby, [16] = mm_invite, [17] = mm_num_members, [18] = mm_member_by_index, [19] = mm_get_data,
    [20] = mm_set_data, [21] = mm_data_count, [22] = mm_data_by_index, [23] = mm_delete_data, [28] = mm_request_data,
    [31] = mm_set_limit, [32] = mm_get_limit, [33] = mm_set_type, [34] = mm_set_joinable, [35] = mm_get_owner,
    [36] = mm_set_owner,
};

/* ---- ISteamNetworking: P2P packets */
static void nw_send(Cpu *c) { RET(sn_send(id_arg(c, 1), P(3), A(4), A(6))); } /* id, data, size, type, channel */
static void nw_available(Cpu *c) { uint32_t n = 0; int ok = sn_packet_size(A(2), &n); if (ok && A(1)) wr32(A(1), n); RET(ok); }
static void nw_read(Cpu *c) { /* dest, size, u32 *read, CSteamID *from, channel */
    uint32_t n = 0; uint64_t from = 0;
    int ok = sn_read(A(5), P(1), A(2), &n, &from);
    if (ok) { if (A(3)) wr32(A(3), n); if (A(4)) wr64(A(4), from); }
    RET(ok);
}
static void nw_yes(Cpu *c) { RET(1); } /* accept, close session, close channel, allow relay */
static void nw_session_state(Cpu *c) { /* id, P2PSessionState_t *: connection active, relayed */
    if (A(3)) { for (int i = 0; i < 20; i += 4) wr32(A(3) + i, 0); wr8(A(3), 1); wr8(A(3) + 3, 1); }
    RET(1);
}
static const Import networking[] = {
    [0] = nw_send, [1] = nw_available, [2] = nw_read, [3] = nw_yes, [4] = nw_yes, [5] = nw_yes,
    [6] = nw_session_state, [7] = nw_yes,
};

static u32 interface(const char *name, const Import *impl, int n) {
    enum { METHODS = 96 };
    u32 object = heap_alloc(4, 16), table = heap_alloc(4 * METHODS, 16);
    for (int i = 0; i < METHODS; i++) {
        char label[64];
        snprintf(label, sizeof label, "%s method %d", name, i);
        Import f = i < n && impl[i] ? impl[i] : method;
        if (!strcmp(name, "SteamUser") && i == 1) f = user_logged_on;
        if (!strcmp(name, "SteamUser") && i == 2) f = get_steam_id;
        if (!strcmp(name, "SteamFriends") && i == 0) f = get_persona_name;
        if (!strcmp(name, "SteamFriends") && i == 21) f = friends_overlay;
        wr32(table + 4 * i, fake_function(label, f));
    }
    wr32(object, table);
    return object;
}
#define INTERFACE(name, impl, n) IMP(name) { static u32 o; if (!o) o = interface(#name, impl, n); RET(o); }
INTERFACE(SteamApps, 0, 0) INTERFACE(SteamFriends, 0, 0) INTERFACE(SteamUser, 0, 0) INTERFACE(SteamUserStats, 0, 0)
INTERFACE(SteamUtils, 0, 0)
INTERFACE(SteamMatchmaking, matchmaking, (int)(sizeof matchmaking / sizeof *matchmaking))
INTERFACE(SteamNetworking, networking, (int)(sizeof networking / sizeof *networking))
IMP(SteamAPI_RestartAppIfNecessary) { RET(0); }
IMP(SteamAPI_Init) { sn_start(); RET(1); }
IMP(SteamAPI_Shutdown) { (void)c; }

/* ---- callbacks. A CCallbackBase object: vtable, flags, callback number; its virtual functions are
   Run(void *), Run(void *, bool, SteamAPICall_t) and GetCallbackSizeBytes(). Callbacks run on the thread that
   calls SteamAPI_RunCallbacks. */
typedef struct { u32 object; int number; } Registered;
typedef struct { u32 object; u64 call; } ResultRegistered;
static pthread_mutex_t reg_lock = PTHREAD_MUTEX_INITIALIZER;
static Registered callbacks[64]; static int ncallbacks;
static ResultRegistered results[64]; static int nresults;
static SnEvent held[32]; static int nheld; /* results which came before the game registered for them */

IMP(SteamAPI_RegisterCallback) {
    pthread_mutex_lock(&reg_lock);
    if (ncallbacks < 64) { callbacks[ncallbacks].object = A(0); callbacks[ncallbacks].number = A(1); ncallbacks++; }
    pthread_mutex_unlock(&reg_lock);
}
IMP(SteamAPI_UnregisterCallback) {
    pthread_mutex_lock(&reg_lock);
    for (int i = 0; i < ncallbacks; i++) if (callbacks[i].object == A(0)) { callbacks[i] = callbacks[--ncallbacks]; i--; }
    pthread_mutex_unlock(&reg_lock);
}
IMP(SteamAPI_RegisterCallResult) {
    pthread_mutex_lock(&reg_lock);
    if (nresults < 64) { results[nresults].object = A(0); results[nresults].call = id_arg(c, 1); nresults++; }
    pthread_mutex_unlock(&reg_lock);
}
IMP(SteamAPI_UnregisterCallResult) {
    pthread_mutex_lock(&reg_lock);
    for (int i = 0; i < nresults; i++) if (results[i].object == A(0) && results[i].call == id_arg(c, 1)) { results[i] = results[--nresults]; i--; }
    pthread_mutex_unlock(&reg_lock);
}

static u32 param(const SnEvent *e) {
    static u32 ring[8]; static int next;
    if (!ring[0]) for (int i = 0; i < 8; i++) ring[i] = heap_alloc(64, 16);
    u32 p = ring[next++ % 8];
    memcpy(host_ptr(p), e->data, e->size);
    return p;
}
static void deliver(Cpu *c, const SnEvent *e) {
    if (e->call) {
        u32 object = 0;
        pthread_mutex_lock(&reg_lock);
        for (int i = 0; i < nresults; i++) if (results[i].call == e->call) { object = results[i].object; results[i] = results[--nresults]; break; }
        if (!object && nheld < 32) held[nheld++] = *e;
        pthread_mutex_unlock(&reg_lock);
        if (!object) return;
        u32 args[5] = {object, param(e), 0, (u32)e->call, (u32)(e->call >> 32)};
        call_guest(c, rd32(rd32(object) + 4), 5, args); /* Run(void *, bool, SteamAPICall_t) */
        return;
    }
    u32 objects[64]; int n = 0;
    pthread_mutex_lock(&reg_lock);
    for (int i = 0; i < ncallbacks; i++) if (callbacks[i].number == e->callback) objects[n++] = callbacks[i].object;
    pthread_mutex_unlock(&reg_lock);
    for (int i = 0; i < n; i++) {
        u32 args[2] = {objects[i], param(e)};
        call_guest(c, rd32(rd32(objects[i])), 2, args); /* Run(void *) */
    }
}
IMP(SteamAPI_RunCallbacks) {
    SnEvent e;
    /* results that waited for their registration */
    SnEvent again[32]; int n = 0;
    pthread_mutex_lock(&reg_lock);
    int keep = 0;
    for (int i = 0; i < nheld; i++) {
        int found = 0;
        for (int k = 0; k < nresults; k++) if (results[k].call == held[i].call) found = 1;
        if (found) again[n++] = held[i]; else held[keep++] = held[i];
    }
    nheld = keep;
    pthread_mutex_unlock(&reg_lock);
    for (int i = 0; i < n; i++) deliver(c, &again[i]);
    while (sn_next_event(&e)) deliver(c, &e);
}
