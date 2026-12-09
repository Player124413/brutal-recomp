#!/usr/bin/env python3
"""Lobby and relay server for the recompiled Brutal Legend: stands in for Steam matchmaking and Steam P2P.

    python3 tools/steamserver.py [--port 27020] [--host 0.0.0.0]

The game side is lift/run/steamnet.c (STEAMSERVER=host:port). One TCP connection per player; frames are
u32 big endian length, u8 type, payload. A player is a 64 bit id which the client keeps in steamid.bin.
Lobbies live only as long as they have members. P2P packets are relayed by id (reliable and ordered, which
is more than the game asks for). Nothing is stored on disk.
"""
import argparse, asyncio, struct, sys, time

HELLO, CREATE, JOIN, LEAVE, LIST, SETDATA, DELDATA, SETLIMIT, SETTYPE, SETJOINABLE, REQDATA, P2P, SETOWNER, INVITE = range(1, 15)
CREATED, JOINED, LISTED, STATE, P2PIN, INVITED, P2PFAIL = range(101, 108)
LOBBY_BASE = 0x0184000000000000      # universe 1, type chat, lobby instance flag
MAX_FRAME = 1 << 20


class Reader:
    def __init__(self, b): self.b, self.i = b, 0
    def u8(self): v = self.b[self.i]; self.i += 1; return v
    def u32(self): v, = struct.unpack_from(">I", self.b, self.i); self.i += 4; return v
    def u64(self): v, = struct.unpack_from(">Q", self.b, self.i); self.i += 8; return v
    def s(self):
        n, = struct.unpack_from(">H", self.b, self.i); self.i += 2
        v = self.b[self.i:self.i + n].decode("utf-8", "replace"); self.i += n; return v
    def rest(self): return self.b[self.i:]


def s(v): b = v.encode(); return struct.pack(">H", len(b)) + b


class Lobby:
    def __init__(self, id, owner, type, maxm):
        self.id, self.owner, self.type, self.maxm, self.joinable = id, owner, type, maxm, 1
        self.members, self.data = [owner], {}

    def pack(self):
        out = struct.pack(">QQIIBI", self.id, self.owner, self.type, self.maxm, self.joinable, len(self.members))
        out += b"".join(struct.pack(">Q", m) for m in self.members)
        out += struct.pack(">I", len(self.data))
        for k, v in self.data.items(): out += s(k) + s(v)
        return out


class Server:
    def __init__(self):
        self.players = {}        # id -> Client
        self.lobbies = {}
        self.next_lobby = 1

    async def handle(self, reader, writer):
        c = Client(self, reader, writer)
        try:
            while True:
                head = await reader.readexactly(4)
                n, = struct.unpack(">I", head)
                if n < 1 or n > MAX_FRAME: break
                body = await reader.readexactly(n)
                self.dispatch(c, body[0], Reader(body[1:]))
        except (asyncio.IncompleteReadError, ConnectionError):
            pass
        finally:
            self.drop(c)
            writer.close()

    def log(self, *a): print(time.strftime("%H:%M:%S"), *a, flush=True)

    def dispatch(self, c, t, r):
        try:
            if t == HELLO:
                c.id, c.name = r.u64(), r.s()
                old = self.players.get(c.id)
                if old and old is not c: self.drop(old); old.writer.close()
                self.players[c.id] = c
                self.log("hello", hex(c.id), c.name)
                return
            if c.id is None: return
            if t == CREATE:
                req, typ, maxm = r.u32(), r.u32(), r.u32()
                self.leave_all(c)
                lid = LOBBY_BASE | self.next_lobby; self.next_lobby += 1
                self.lobbies[lid] = L = Lobby(lid, c.id, typ, max(1, min(maxm, 250)))
                c.lobbies.add(lid)
                self.log("lobby", hex(lid), "created by", c.name)
                c.send(CREATED, struct.pack(">IIQ", req, 1, lid))
                self.broadcast(L)
            elif t == JOIN:
                req, lid = r.u32(), r.u64()
                L = self.lobbies.get(lid)
                if not L: resp = 3          # k_EChatRoomEnterResponseDoesntExist
                elif c.id in L.members: resp = 1
                elif not L.joinable: resp = 4  # NotAllowed
                elif len(L.members) >= L.maxm: resp = 5  # Full
                else: resp = 1
                if resp == 1 and L:
                    if c.id not in L.members:
                        self.leave_all(c); L.members.append(c.id); c.lobbies.add(lid)
                        self.log(c.name, "joined", hex(lid))
                c.send(JOINED, struct.pack(">IIQ", req, resp, lid))
                if resp == 1: self.broadcast(L)
            elif t == LEAVE:
                self.leave(c, r.u64())
            elif t == LIST:
                req = r.u32()
                pub = [L for L in self.lobbies.values() if L.type == 2]
                out = struct.pack(">II", req, len(pub)) + b"".join(L.pack() for L in pub)
                c.send(LISTED, out)
            elif t in (SETDATA, DELDATA, SETLIMIT, SETTYPE, SETJOINABLE, SETOWNER):
                L = self.lobbies.get(r.u64())
                if not L or L.owner != c.id: return     # only the owner changes a lobby
                if t == SETDATA: k, v = r.s(), r.s(); L.data[k] = v
                elif t == DELDATA: L.data.pop(r.s(), None)
                elif t == SETLIMIT: L.maxm = max(1, r.u32())
                elif t == SETTYPE: L.type = r.u32()
                elif t == SETJOINABLE: L.joinable = r.u8()
                elif t == SETOWNER:
                    n = r.u64()
                    if n in L.members: L.owner = n
                self.broadcast(L)
            elif t == REQDATA:
                L = self.lobbies.get(r.u64())
                if L: c.send(STATE, L.pack())
            elif t == P2P:
                dst, ch, data = r.u64(), r.u32(), r.rest()
                d = self.players.get(dst)
                if d: d.send(P2PIN, struct.pack(">QI", c.id, ch) + data)
                else: c.send(P2PFAIL, struct.pack(">Q", dst))
            elif t == INVITE:
                lid, target = r.u64(), r.u64()
                if target == 0:     # everybody who is not in a lobby: the stand-in for Steam's friends list
                    for d in list(self.players.values()):
                        if d is not c and not d.lobbies:
                            d.send(INVITED, struct.pack(">QQ", lid, c.id)); self.log(c.name, "invites", d.name)
                else:
                    d = self.players.get(target)
                    if d: d.send(INVITED, struct.pack(">QQ", lid, c.id))
        except (struct.error, IndexError):
            self.log("bad frame from", c.name, t)

    def broadcast(self, L):
        data = L.pack()
        for m in L.members:
            p = self.players.get(m)
            if p: p.send(STATE, data)

    def leave(self, c, lid):
        L = self.lobbies.get(lid)
        c.lobbies.discard(lid)
        if not L or c.id not in L.members: return
        L.members.remove(c.id)
        self.log(c.name, "left", hex(lid))
        if not L.members:
            del self.lobbies[lid]; self.log("lobby", hex(lid), "closed")
            return
        if L.owner == c.id: L.owner = L.members[0]
        self.broadcast(L)

    def leave_all(self, c):
        for lid in list(c.lobbies): self.leave(c, lid)

    def drop(self, c):
        self.leave_all(c)
        if c.id is not None and self.players.get(c.id) is c:
            del self.players[c.id]
            self.log("gone", hex(c.id), c.name)


class Client:
    def __init__(self, server, reader, writer):
        self.server, self.reader, self.writer = server, reader, writer
        self.id, self.name, self.lobbies = None, "?", set()

    def send(self, t, payload=b""):
        try: self.writer.write(struct.pack(">IB", len(payload) + 1, t) + payload)
        except Exception: pass


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="0.0.0.0"); ap.add_argument("--port", type=int, default=27020)
    a = ap.parse_args()
    srv = Server()
    server = await asyncio.start_server(srv.handle, a.host, a.port)
    print(f"steam server on {a.host}:{a.port}", flush=True)
    async with server: await server.serve_forever()

if __name__ == "__main__":
    try: asyncio.run(main())
    except KeyboardInterrupt: pass
