/* BSD sockets for the game's LAN play (UDP lobby broadcast and sessions) and the Havok debugger (TCP).
   Guest numbers are i386 Linux: the address family, socket types, options and error numbers are
   translated, struct sockaddr_in is rebuilt on the host (BSD systems have a length byte in it), timeval and
   fd_set are converted. Descriptors are host descriptors. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "runtime.h"
#ifdef __SWITCH__
#include <switch.h>
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

void net_sockets_ready(void);
static void sockets_ready(void) { net_sockets_ready(); }
void net_sockets_ready(void) {
#ifdef __SWITCH__
    static int done;
    if (!done) { done = 1; if (R_FAILED(socketInitializeDefault())) fprintf(stderr, "socketInitializeDefault failed\n"); }
#endif
}
static int fail(void) { set_guest_errno(guest_errno_of(errno)); return -1; }
static int result(int r) { return r < 0 ? fail() : r; }

/* the guest's struct sockaddr_in: u16 family, u16 port (network order), u32 address (network order), 8 zero bytes */
static void host_addr(u32 g, struct sockaddr_in *h) {
    memset(h, 0, sizeof *h);
    h->sin_family = AF_INET;
    h->sin_port = (in_port_t)rd16(g + 2);
    h->sin_addr.s_addr = rd32(g + 4);
}
static void guest_addr(u32 g, u32 lenp, const struct sockaddr_in *h) {
    if (!g) return;
    u32 room = lenp ? rd32(lenp) : 16;
    u8 b[16] = {2, 0};
    memcpy(b + 2, &h->sin_port, 2);
    memcpy(b + 4, &h->sin_addr.s_addr, 4);
    for (u32 i = 0; i < 16 && i < room; i++) wr8(g + i, b[i]);
    if (lenp) wr32(lenp, 16);
}
static int msg_flags(u32 g) {
    int f = MSG_NOSIGNAL;
    if (g & 2) f |= MSG_PEEK;
#ifdef MSG_DONTWAIT
    if (g & 0x40) f |= MSG_DONTWAIT;
#endif
    return f;
}

IMP(socket) {
    sockets_ready();
    int type = A(1) & 0xf; /* SOCK_STREAM 1, SOCK_DGRAM 2: the same everywhere */
    if (A(0) != 2) { set_guest_errno(97 /* EAFNOSUPPORT */); RET(-1); return; }
    RET(result(socket(AF_INET, type, A(2))));
}
IMP(bind) { struct sockaddr_in a; host_addr(A(1), &a); RET(result(bind(A(0), (struct sockaddr *)&a, sizeof a))); }
IMP(connect) { struct sockaddr_in a; host_addr(A(1), &a); RET(result(connect(A(0), (struct sockaddr *)&a, sizeof a))); }
IMP(listen) { RET(result(listen(A(0), A(1)))); }
IMP(accept) {
    struct sockaddr_in a; socklen_t n = sizeof a;
    int r = accept(A(0), (struct sockaddr *)&a, &n);
    if (r >= 0) guest_addr(A(1), A(2), &a);
    RET(result(r));
}
IMP(send) { RET(result(send(A(0), P(1), A(2), msg_flags(A(3))))); }
IMP(recv) { RET(result(recv(A(0), P(1), A(2), msg_flags(A(3))))); }
IMP(sendto) {
    struct sockaddr_in a;
    if (!A(4)) { RET(result(send(A(0), P(1), A(2), msg_flags(A(3))))); return; }
    host_addr(A(4), &a);
    RET(result(sendto(A(0), P(1), A(2), msg_flags(A(3)), (struct sockaddr *)&a, sizeof a)));
}
IMP(recvfrom) {
    struct sockaddr_in a; socklen_t n = sizeof a;
    memset(&a, 0, sizeof a);
    int r = recvfrom(A(0), P(1), A(2), msg_flags(A(3)), A(4) ? (struct sockaddr *)&a : 0, A(4) ? &n : 0);
    if (r >= 0) guest_addr(A(4), A(5), &a);
    RET(result(r));
}
IMP(getsockname) {
    struct sockaddr_in a; socklen_t n = sizeof a;
    int r = getsockname(A(0), (struct sockaddr *)&a, &n);
    if (!r) guest_addr(A(1), A(2), &a);
    RET(result(r));
}
IMP(getpeername) {
    struct sockaddr_in a; socklen_t n = sizeof a;
    int r = getpeername(A(0), (struct sockaddr *)&a, &n);
    if (!r) guest_addr(A(1), A(2), &a);
    RET(result(r));
}
IMP(setsockopt) { /* level SOL_SOCKET 1 or IPPROTO_TCP 6, int values; everything else is accepted and ignored */
    int level = -1, name = -1, v = A(3) && A(4) >= 4 ? (int)rd32(A(3)) : 0;
    if (A(1) == 1) {
        level = SOL_SOCKET;
        switch (A(2)) {
        case 2: name = SO_REUSEADDR; break;
        case 6: name = SO_BROADCAST; break;
        case 7: name = SO_SNDBUF; break;
        case 8: name = SO_RCVBUF; break;
        }
    } else if (A(1) == 6 && A(2) == 1) { level = IPPROTO_TCP; name = TCP_NODELAY; }
    if (name < 0) { RET(0); return; }
    RET(result(setsockopt(A(0), level, name, &v, sizeof v)));
}
IMP(ioctl) { /* FIONBIO 0x5421, FIONREAD 0x541b */
    if (A(1) == 0x5421) {
        int fl = fcntl(A(0), F_GETFL, 0);
        if (fl < 0) { RET(fail()); return; }
        fl = rd32(A(2)) ? fl | O_NONBLOCK : fl & ~O_NONBLOCK;
        RET(result(fcntl(A(0), F_SETFL, fl)));
    } else { set_guest_errno(25 /* ENOTTY */); RET(-1); }
}

/* fd_set: 1024 bits in 32 bit words, bit fd % 32 of word fd / 32 */
static void set_in(u32 g, fd_set *h, int n, int *any) {
    FD_ZERO(h);
    for (int fd = 0; g && fd < n && fd < FD_SETSIZE; fd++)
        if (rd32(g + 4 * (fd / 32)) >> (fd % 32) & 1) { FD_SET(fd, h); *any = 1; }
}
static void set_out(u32 g, const fd_set *h, int n) {
    for (int w = 0; g && w * 32 < n; w++) {
        u32 v = 0;
        for (int b = 0; b < 32 && w * 32 + b < n && w * 32 + b < FD_SETSIZE; b++) if (FD_ISSET(w * 32 + b, h)) v |= 1u << b;
        wr32(g + 4 * w, v);
    }
}
IMP(select) {
    int n = A(0);
    if (n < 0 || n > 1024) { set_guest_errno(22); RET(-1); return; }
    fd_set r, w, x; int any = 0;
    set_in(A(1), &r, n, &any); set_in(A(2), &w, n, &any); set_in(A(3), &x, n, &any);
    struct timeval tv, *t = 0;
    if (A(4)) { tv.tv_sec = (s32)rd32(A(4)); tv.tv_usec = (s32)rd32(A(4) + 4); t = &tv; }
    int rc = select(n > FD_SETSIZE ? FD_SETSIZE : n, &r, &w, &x, t);
    if (rc >= 0) { set_out(A(1), &r, n); set_out(A(2), &w, n); set_out(A(3), &x, n); }
    RET(result(rc));
}

/* ---- names */
static u32 local_ip(void) { /* the address of the interface towards the internet; nothing is sent */
    sockets_ready();
    u32 ip = 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in to; memset(&to, 0, sizeof to);
    to.sin_family = AF_INET; to.sin_port = htons(53); to.sin_addr.s_addr = htonl(0x08080808);
    if (!connect(s, (struct sockaddr *)&to, sizeof to)) {
        struct sockaddr_in me; socklen_t n = sizeof me;
        if (!getsockname(s, (struct sockaddr *)&me, &n)) ip = me.sin_addr.s_addr;
    }
    close(s);
    return ip;
}
IMP(gethostname) {
    char name[128] = "";
    if (gethostname(name, sizeof name - 1) || !name[0]) strcpy(name, "localhost");
    strncpy(S(0), name, A(1));
    RET(0);
}
IMP(gethostbyname) { /* struct hostent of the guest: name, aliases, type, length, address list */
    static u32 ent, addr;
    sockets_ready();
    if (!ent) { ent = heap_alloc(20, 16); addr = heap_alloc(32, 16); }
    const char *name = S(0);
    u32 ip = inet_addr(name);
    if (ip == 0xffffffffu) {
        struct hostent *h = gethostbyname(name);
        ip = h && h->h_addrtype == AF_INET && h->h_addr_list[0] ? *(u32 *)h->h_addr_list[0] : 0;
        char self[128] = "";
        /* the own name often resolves to 127.x: give the address other machines can reach */
        if ((!ip || (ip & 0xff) == 127) && (!gethostname(self, sizeof self - 1) && !strcmp(self, name))) { u32 l = local_ip(); if (l) ip = l; }
        if (!ip) { set_guest_errno(2); RET(0); return; }
    }
    u32 nm = addr + 16;
    strncpy((char *)host_ptr(nm), name, 15); ((char *)host_ptr(nm))[15] = 0;
    memcpy(host_ptr(addr), &ip, 4);
    wr32(addr + 8, addr); wr32(addr + 12, 0);       /* address list: [&ip, NULL] */
    wr32(ent, nm); wr32(ent + 4, addr + 12);        /* name, no aliases */
    wr32(ent + 8, 2); wr32(ent + 12, 4); wr32(ent + 16, addr + 8);
    RET(ent);
}
IMP(inet_addr) { RET(A(0) ? inet_addr(S(0)) : 0xffffffffu); }
IMP(inet_ntoa) {
    static u32 s;
    if (!s) s = heap_alloc(20, 16);
    struct in_addr a; a.s_addr = A(0);
    snprintf((char *)host_ptr(s), 20, "%s", inet_ntoa(a));
    RET(s);
}
