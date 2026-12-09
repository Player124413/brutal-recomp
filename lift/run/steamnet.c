#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include "steamnet.h"

void net_sockets_ready(void);

enum { HELLO = 1, CREATE, JOIN, LEAVE, LIST, SETDATA, DELDATA, SETLIMIT, SETTYPE, SETJOINABLE, REQDATA, P2P, SETOWNER, INVITE };
enum { CREATED = 101, JOINED, LISTED, STATE, P2PIN, INVITED, P2PFAIL };
enum { MAXL = 128, MAXM = 32, MAXD = 64, KV = 8192, QUEUE = 256, PACKETS = 512, CHANNELS = 16 };

typedef struct { char *k, *v; } Pair;
typedef struct {
    uint64_t id, owner; uint32_t type, maxm; int joinable;
    int nmembers; uint64_t members[MAXM];
    int ndata; Pair data[MAXD];
} Lobby;
typedef struct { uint8_t *data; uint32_t size; uint64_t from; int channel; } Packet;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int sock = -1, started;
static uint64_t my_id; static char my_name[64] = "Player";
static Lobby lobbies[MAXL]; static int nlobbies;
static uint64_t list_ids[MAXL]; static int nlist;
static SnEvent queue[QUEUE]; static int qhead, qtail;
static Packet packets[PACKETS]; static int phead, ptail;
static uint64_t next_call = 1;
static uint64_t known[256]; static int nknown;
static int is_known(uint64_t id) { for (int i = 0; i < nknown; i++) if (known[i] == id) return 1; return 0; }
static void know(uint64_t id) { if (!is_known(id)) known[nknown++ % 256] = id; if (nknown > 512) nknown = 256; }
static struct { uint64_t call; int kind; } pending[64]; /* by request id: low 6 bits */

int sn_enabled(void) { const char *s = getenv("STEAMSERVER"); return s && *s; }

/* ---- the id of this player: kept in steamid.bin so that it survives restarts */
static uint64_t load_id(void) {
    uint64_t id = 0;
    FILE *f = fopen("steamid.bin", "rb");
    if (f) { if (fread(&id, 8, 1, f) != 1) id = 0; fclose(f); }
    if ((id >> 32) != 0x01100001u) {
        uint32_t r = 0; FILE *u = fopen("/dev/urandom", "rb");
        if (u) { if (fread(&r, 4, 1, u) != 1) r = 0; fclose(u); }
        if (!r) r = (uint32_t)time(0) * 2654435761u ^ (uint32_t)getpid();
        id = 0x0110000100000000ull | (r ? r : 1);
        f = fopen("steamid.bin", "wb"); if (f) { fwrite(&id, 8, 1, f); fclose(f); }
    }
    return id;
}
uint64_t sn_my_id(void) {
    pthread_mutex_lock(&lock);
    if (!my_id) {
        const char *e = getenv("STEAMID");
        my_id = e && *e ? strtoull(e, 0, 0) : load_id();
        const char *n = getenv("PLAYERNAME");
        if (n && *n) snprintf(my_name, sizeof my_name, "%s", n);
    }
    uint64_t id = my_id;
    pthread_mutex_unlock(&lock);
    return id;
}
const char *sn_my_name(void) { sn_my_id(); return my_name; }

/* ---- frames */
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void put64(uint8_t *p, uint64_t v) { put32(p, v >> 32); put32(p + 4, (uint32_t)v); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) << 32 | get32(p + 4); }

typedef struct { uint8_t *b; size_t n, cap; } Buf;
static void bput(Buf *b, const void *d, size_t n) {
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 64; b->b = realloc(b->b, b->cap); }
    memcpy(b->b + b->n, d, n); b->n += n;
}
static void b8(Buf *b, int v) { uint8_t x = v; bput(b, &x, 1); }
static void b32(Buf *b, uint32_t v) { uint8_t x[4]; put32(x, v); bput(b, x, 4); }
static void b64(Buf *b, uint64_t v) { uint8_t x[8]; put64(x, v); bput(b, x, 8); }
static void bstr(Buf *b, const char *s) { size_t n = strlen(s); if (n > 65535) n = 65535; uint8_t x[2] = {n >> 8, n}; bput(b, x, 2); bput(b, s, n); }

/* called with the lock held or not: sending has its own serialisation through the lock */
static int send_frame(int type, const uint8_t *payload, size_t n) {
    if (sock < 0) return 0;
    uint8_t head[5]; put32(head, n + 1); head[4] = type;
    Buf f = {0}; bput(&f, head, 5); if (n) bput(&f, payload, n);
    size_t off = 0; int ok = 1;
    while (off < f.n) {
        ssize_t w = send(sock, f.b + off, f.n - off, MSG_NOSIGNAL);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; ok = 0; break; }
        off += w;
    }
    free(f.b);
    return ok;
}
static int send_buf(int type, Buf *b) { int r = send_frame(type, b->b, b->n); free(b->b); return r; }

/* ---- events */
static void push_event(int callback, uint64_t call, const void *data, int size) {
    int next = (qtail + 1) % QUEUE;
    if (next == qhead) return; /* full: dropped */
    SnEvent *e = &queue[qtail]; memset(e, 0, sizeof *e);
    e->callback = callback; e->call = call; e->size = size; memcpy(e->data, data, size);
    qtail = next;
}
static void le32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void le64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }

/* ---- lobby cache */
static Lobby *find(uint64_t id) { for (int i = 0; i < nlobbies; i++) if (lobbies[i].id == id) return &lobbies[i]; return 0; }
static void clear_data(Lobby *l) { for (int i = 0; i < l->ndata; i++) { free(l->data[i].k); free(l->data[i].v); } l->ndata = 0; }
static Lobby *slot(uint64_t id) {
    Lobby *l = find(id);
    if (l) return l;
    if (nlobbies == MAXL) { clear_data(&lobbies[0]); memmove(&lobbies[0], &lobbies[1], sizeof(Lobby) * (MAXL - 1)); nlobbies--; }
    l = &lobbies[nlobbies++]; memset(l, 0, sizeof *l); l->id = id;
    return l;
}
static void set_pair(Lobby *l, const char *k, const char *v) {
    for (int i = 0; i < l->ndata; i++) if (!strcmp(l->data[i].k, k)) { free(l->data[i].v); l->data[i].v = strdup(v); return; }
    if (l->ndata < MAXD) { l->data[l->ndata].k = strdup(k); l->data[l->ndata].v = strdup(v); l->ndata++; }
}
/* a lobby as the server packs it; returns the bytes used, 0 if short */
static size_t parse_lobby(const uint8_t *p, size_t n) {
    if (n < 33) return 0;
    uint64_t id = get64(p); size_t o = 8;
    Lobby tmp; memset(&tmp, 0, sizeof tmp);
    tmp.owner = get64(p + o); o += 8; tmp.type = get32(p + o); o += 4; tmp.maxm = get32(p + o); o += 4;
    tmp.joinable = p[o++]; uint32_t nm = get32(p + o); o += 4;
    if (n < o + 8ull * nm + 4) return 0;
    for (uint32_t i = 0; i < nm; i++, o += 8) if (i < MAXM) tmp.members[tmp.nmembers++] = get64(p + o);
    uint32_t nd = get32(p + o); o += 4;
    Lobby *l = slot(id);
    clear_data(l);
    l->owner = tmp.owner; l->type = tmp.type; l->maxm = tmp.maxm; l->joinable = tmp.joinable;
    l->nmembers = tmp.nmembers; memcpy(l->members, tmp.members, sizeof tmp.members);
    for (uint32_t i = 0; i < nd; i++) {
        if (n < o + 2) return 0;
        size_t kl = p[o] << 8 | p[o + 1]; o += 2;
        if (n < o + kl + 2) return 0;
        char *k = strndup((const char *)p + o, kl); o += kl;
        size_t vl = p[o] << 8 | p[o + 1]; o += 2;
        if (n < o + vl) { free(k); return 0; }
        char *v = strndup((const char *)p + o, vl); o += vl;
        set_pair(l, k, v); free(k); free(v);
    }
    return o;
}

static uint64_t finish_call(uint32_t req, int callback, const void *data, int size) {
    uint64_t call = pending[req & 63].call;
    if (call) { pending[req & 63].call = 0; push_event(callback, call, data, size); }
    return call;
}

static void handle(int type, const uint8_t *p, size_t n) {
    if (getenv("STEAMLOG") && type != P2PIN) fprintf(stderr, "steam: server frame %d (%zu bytes)\n", type, n);
    pthread_mutex_lock(&lock);
    switch (type) {
    case CREATED: if (n >= 16) {
        uint8_t d[12]; le32(d, get32(p + 4)); le64(d + 4, get64(p + 8));
        finish_call(get32(p), 513, d, 12);
    } break;
    case JOINED: if (n >= 16) {
        uint8_t d[20] = {0}; le64(d, get64(p + 8)); le32(d + 16, get32(p + 4));
        finish_call(get32(p), 504, d, 20);
    } break;
    case LISTED: if (n >= 8) {
        uint32_t req = get32(p), cnt = get32(p + 4); size_t o = 8;
        nlist = 0;
        for (uint32_t i = 0; i < cnt; i++) {
            size_t u = parse_lobby(p + o, n - o); if (!u) break;
            if (nlist < MAXL) list_ids[nlist++] = get64(p + o);
            o += u;
        }
        uint8_t d[4]; le32(d, nlist);
        finish_call(req, 510, d, 4);
    } break;
    case STATE: {
        if (parse_lobby(p, n)) {
            uint8_t d[20] = {0}; le64(d, get64(p)); le64(d + 8, get64(p)); d[16] = 1;
            push_event(505, 0, d, 20);
        }
    } break;
    case P2PIN: if (n >= 12) {
        int next = (ptail + 1) % PACKETS;
        if (next != phead) {
            if (!is_known(get64(p))) { uint8_t d[8]; le64(d, get64(p)); know(get64(p)); push_event(1202, 0, d, 8); }
            Packet *k = &packets[ptail]; k->from = get64(p); k->channel = get32(p + 8) % CHANNELS;
            k->size = n - 12; k->data = malloc(k->size ? k->size : 1); memcpy(k->data, p + 12, k->size); ptail = next;
        }
    } break;
    case INVITED: if (n >= 16) {
        uint8_t d[16]; le64(d, get64(p)); le64(d + 8, get64(p + 8));
        push_event(333, 0, d, 16); /* GameLobbyJoinRequested_t */
    } break;
    case P2PFAIL: if (n >= 8) {
        uint8_t d[12] = {0}; le64(d, get64(p)); d[8] = 4; /* k_EP2PSessionErrorTimeout */
        push_event(1203, 0, d, 12);
    } break;
    }
    pthread_mutex_unlock(&lock);
}

static int read_all(int fd, uint8_t *b, size_t n) {
    size_t off = 0;
    while (off < n) { ssize_t r = recv(fd, b + off, n - off, 0); if (r <= 0) { if (r < 0 && errno == EINTR) continue; return 0; } off += r; }
    return 1;
}
static void *reader(void *arg) {
    int fd = (int)(intptr_t)arg;
    for (;;) {
        uint8_t head[5];
        if (!read_all(fd, head, 5)) break;
        uint32_t len = get32(head);
        if (len < 1 || len > (1u << 20)) break;
        uint8_t *body = malloc(len);
        if (!read_all(fd, body, len - 1)) { free(body); break; }
        handle(head[4], body, len - 1);
        free(body);
    }
    pthread_mutex_lock(&lock);
    if (sock == fd) { close(fd); sock = -1; }
    for (int i = 0; i < 64; i++) if (pending[i].call) { /* the calls that will not be answered */
        uint64_t call = pending[i].call; pending[i].call = 0;
        uint8_t d[20] = {0};
        if (pending[i].kind == 513) { le32(d, 2); push_event(513, call, d, 12); }       /* k_EResultFail */
        else if (pending[i].kind == 504) { le32(d + 16, 5); push_event(504, call, d, 20); } /* Error */
        else { push_event(510, call, d, 4); }
    }
    pthread_mutex_unlock(&lock);
    return 0;
}

void sn_start(void) {
    if (!sn_enabled()) return;
    uint64_t id = sn_my_id();
    static time_t last_try;
    pthread_mutex_lock(&lock);
    time_t now = time(0);
    if (sock >= 0 || (last_try && now - last_try < 5)) { pthread_mutex_unlock(&lock); return; }
    last_try = now;
    pthread_mutex_unlock(&lock);
    net_sockets_ready();
    char host[256]; int port = 27020;
    snprintf(host, sizeof host, "%s", getenv("STEAMSERVER"));
    char *colon = strrchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); }
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(port);
    a.sin_addr.s_addr = inet_addr(host);
    if (a.sin_addr.s_addr == 0xffffffffu) {
        struct hostent *h = gethostbyname(host);
        if (!h || h->h_addrtype != AF_INET) { fprintf(stderr, "steam server %s: no such host\n", host); return; }
        memcpy(&a.sin_addr, h->h_addr_list[0], 4);
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return;
    /* connect with a time limit of 3 s: a server that is down must not stall the game */
    int fl = fcntl(fd, F_GETFL, 0); fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    int cr = connect(fd, (struct sockaddr *)&a, sizeof a), err = cr ? errno : 0;
    if (cr && (err == EINPROGRESS || err == EWOULDBLOCK)) {
        fd_set w; FD_ZERO(&w); FD_SET(fd, &w);
        struct timeval tv = {3, 0};
        socklen_t el = sizeof err;
        err = select(fd + 1, 0, &w, 0, &tv) > 0 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) ? err : ETIMEDOUT;
    }
    if (err) { fprintf(stderr, "steam server %s:%d: %s\n", host, port, strerror(err)); close(fd); return; }
    fcntl(fd, F_SETFL, fl);
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    pthread_mutex_lock(&lock);
    sock = fd; started = 1;
    Buf b = {0}; b64(&b, id); bstr(&b, my_name);
    pthread_mutex_unlock(&lock);
    send_buf(HELLO, &b);
    pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_create(&t, &at, reader, (void *)(intptr_t)fd);
    fprintf(stderr, "steam server %s:%d connected as %016llx %s\n", host, port, (unsigned long long)id, my_name);
}

/* ---- calls */
static uint64_t new_call(int kind, uint32_t *req) {
    sn_start();
    pthread_mutex_lock(&lock);
    uint64_t call = next_call++;
    *req = (uint32_t)call;
    pending[*req & 63].call = call; pending[*req & 63].kind = kind;
    pthread_mutex_unlock(&lock);
    return call;
}
static void fail_call(uint32_t req, int kind) {
    uint8_t d[20] = {0};
    pthread_mutex_lock(&lock);
    uint64_t call = pending[req & 63].call; pending[req & 63].call = 0;
    if (kind == 513) { le32(d, 2); push_event(513, call, d, 12); }
    else if (kind == 504) { le32(d + 16, 5); push_event(504, call, d, 20); }
    else push_event(510, call, d, 4);
    pthread_mutex_unlock(&lock);
}
uint64_t sn_request_lobby_list(void) {
    if (getenv("STEAMLOG")) fprintf(stderr, "steam: list lobbies\n");
    uint32_t req; uint64_t call = new_call(510, &req);
    Buf b = {0}; b32(&b, req);
    if (!send_buf(LIST, &b)) fail_call(req, 510);
    return call;
}
uint64_t sn_create_lobby(uint32_t type, uint32_t maxm) {
    if (getenv("STEAMLOG")) fprintf(stderr, "steam: create lobby type %u max %u\n", type, maxm);
    uint32_t req; uint64_t call = new_call(513, &req);
    Buf b = {0}; b32(&b, req); b32(&b, type); b32(&b, maxm);
    if (!send_buf(CREATE, &b)) fail_call(req, 513);
    return call;
}
uint64_t sn_join_lobby(uint64_t lobby) {
    if (getenv("STEAMLOG")) fprintf(stderr, "steam: join lobby %016llx\n", (unsigned long long)lobby);
    uint32_t req; uint64_t call = new_call(504, &req);
    Buf b = {0}; b32(&b, req); b64(&b, lobby);
    if (!send_buf(JOIN, &b)) fail_call(req, 504);
    return call;
}
void sn_leave_lobby(uint64_t lobby) {
    Buf b = {0}; b64(&b, lobby); send_buf(LEAVE, &b);
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby);
    if (l) { for (int i = 0; i < l->nmembers; i++) if (l->members[i] == my_id) { memmove(&l->members[i], &l->members[i + 1], 8 * (l->nmembers - i - 1)); l->nmembers--; break; } }
    pthread_mutex_unlock(&lock);
}

/* settings of a lobby: only the owner may change them; the local copy changes at once (as in Steam) */
static int owner_of(Lobby *l) { return l && l->owner == my_id; }
int sn_set_data(uint64_t lobby, const char *key, const char *value) {
    if (getenv("STEAMLOG")) fprintf(stderr, "steam: set data %s (%zu bytes)\n", key, strlen(value));
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby); int ok = owner_of(l);
    if (ok) set_pair(l, key, value);
    pthread_mutex_unlock(&lock);
    if (ok) { Buf b = {0}; b64(&b, lobby); bstr(&b, key); bstr(&b, value); send_buf(SETDATA, &b); }
    return ok;
}
int sn_delete_data(uint64_t lobby, const char *key) {
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby); int ok = owner_of(l);
    if (ok) for (int i = 0; i < l->ndata; i++) if (!strcmp(l->data[i].k, key)) {
        free(l->data[i].k); free(l->data[i].v); memmove(&l->data[i], &l->data[i + 1], sizeof(Pair) * (l->ndata - i - 1)); l->ndata--; break; }
    pthread_mutex_unlock(&lock);
    if (ok) { Buf b = {0}; b64(&b, lobby); bstr(&b, key); send_buf(DELDATA, &b); }
    return ok;
}
static int set_field(uint64_t lobby, int type, uint32_t v, int width) {
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby); int ok = owner_of(l);
    if (ok) { if (type == SETLIMIT) l->maxm = v; else if (type == SETTYPE) l->type = v; else l->joinable = v; }
    pthread_mutex_unlock(&lock);
    if (ok) { Buf b = {0}; b64(&b, lobby); if (width == 1) b8(&b, v); else b32(&b, v); send_buf(type, &b); }
    return ok;
}
int sn_set_member_limit(uint64_t lobby, uint32_t n) { return set_field(lobby, SETLIMIT, n, 4); }
int sn_set_type(uint64_t lobby, uint32_t t) { return set_field(lobby, SETTYPE, t, 4); }
int sn_set_joinable(uint64_t lobby, int j) { return set_field(lobby, SETJOINABLE, j != 0, 1); }
int sn_set_owner(uint64_t lobby, uint64_t owner) {
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby); int ok = owner_of(l);
    if (ok) l->owner = owner;
    pthread_mutex_unlock(&lock);
    if (ok) { Buf b = {0}; b64(&b, lobby); b64(&b, owner); send_buf(SETOWNER, &b); }
    return ok;
}
void sn_request_data(uint64_t lobby) { Buf b = {0}; b64(&b, lobby); send_buf(REQDATA, &b); }
int sn_invite(uint64_t lobby, uint64_t user) { Buf b = {0}; b64(&b, lobby); b64(&b, user); return send_buf(INVITE, &b); }

/* the lobby this player is in (the last one entered or created) */
uint64_t sn_current_lobby(void) {
    uint64_t v = 0;
    pthread_mutex_lock(&lock);
    for (int i = nlobbies - 1; i >= 0 && !v; i--)
        for (int k = 0; k < lobbies[i].nmembers; k++) if (lobbies[i].members[k] == my_id) { v = lobbies[i].id; break; }
    pthread_mutex_unlock(&lock);
    return v;
}

/* ---- reading the cache */
int sn_get_data(uint64_t lobby, const char *key, char *out, int cap) {
    int found = 0;
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby);
    for (int i = 0; l && i < l->ndata; i++) if (!strcmp(l->data[i].k, key)) { snprintf(out, cap, "%s", l->data[i].v); found = 1; break; }
    pthread_mutex_unlock(&lock);
    if (!found && cap > 0) out[0] = 0;
    return found;
}
int sn_data_count(uint64_t lobby) { pthread_mutex_lock(&lock); Lobby *l = find(lobby); int n = l ? l->ndata : 0; pthread_mutex_unlock(&lock); return n; }
int sn_data_at(uint64_t lobby, int i, char *key, int kcap, char *value, int vcap) {
    int ok = 0;
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby);
    if (l && i >= 0 && i < l->ndata) { snprintf(key, kcap, "%s", l->data[i].k); snprintf(value, vcap, "%s", l->data[i].v); ok = 1; }
    pthread_mutex_unlock(&lock);
    return ok;
}
#define FIELD(name, type, expr) type name(uint64_t lobby) { pthread_mutex_lock(&lock); Lobby *l = find(lobby); type v = l ? (expr) : 0; pthread_mutex_unlock(&lock); return v; }
FIELD(sn_owner, uint64_t, l->owner)
FIELD(sn_member_limit_, int, (int)l->maxm)
FIELD(sn_member_count, int, l->nmembers)
int sn_member_limit(uint64_t lobby) { return sn_member_limit_(lobby); }
uint64_t sn_member_at(uint64_t lobby, int i) {
    pthread_mutex_lock(&lock);
    Lobby *l = find(lobby); uint64_t v = l && i >= 0 && i < l->nmembers ? l->members[i] : 0;
    pthread_mutex_unlock(&lock);
    return v;
}
uint64_t sn_lobby_at(int i) { pthread_mutex_lock(&lock); uint64_t v = i >= 0 && i < nlist ? list_ids[i] : 0; pthread_mutex_unlock(&lock); return v; }

/* ---- packets */
int sn_send(uint64_t dst, const void *data, uint32_t size, int channel) {
    if (size > (1u << 19)) return 0;
    pthread_mutex_lock(&lock); know(dst); pthread_mutex_unlock(&lock);
    Buf b = {0}; b64(&b, dst); b32(&b, channel); bput(&b, data, size);
    return send_buf(P2P, &b);
}
static Packet *first_on(int channel) {
    for (int i = phead; i != ptail; i = (i + 1) % PACKETS) if (packets[i].channel == channel) return &packets[i];
    return 0;
}
int sn_packet_size(int channel, uint32_t *size) {
    pthread_mutex_lock(&lock);
    Packet *k = first_on(channel); if (k) *size = k->size;
    pthread_mutex_unlock(&lock);
    return k != 0;
}
int sn_read(int channel, void *dst, uint32_t cap, uint32_t *size, uint64_t *from) {
    pthread_mutex_lock(&lock);
    Packet *k = first_on(channel);
    if (!k) { pthread_mutex_unlock(&lock); return 0; }
    uint32_t n = k->size < cap ? k->size : cap;
    memcpy(dst, k->data, n); if (size) *size = n; if (from) *from = k->from;
    free(k->data);
    /* take it out of the ring: the packets in front of it move back by one */
    int at = (int)(k - packets);
    for (int i = at; i != phead; i = (i + PACKETS - 1) % PACKETS) packets[i] = packets[(i + PACKETS - 1) % PACKETS];
    phead = (phead + 1) % PACKETS;
    pthread_mutex_unlock(&lock);
    return 1;
}
int sn_next_event(SnEvent *e) {
    pthread_mutex_lock(&lock);
    int ok = qhead != qtail;
    if (ok) { *e = queue[qhead]; qhead = (qhead + 1) % QUEUE; }
    pthread_mutex_unlock(&lock);
    return ok;
}
