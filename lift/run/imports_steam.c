/* Steam as a dummy. Every interface is an object whose methods return 0; TRACE
   shows which ones the game calls. */
#include <string.h>
#include "runtime.h"

static void method(Cpu *c) { c->a.e = 0; c->d.e = 0; }
/* CSteamID is returned through a hidden first argument, which the callee pops. */
static void get_steam_id(Cpu *c) {
    wr64(A(0), 0x0110000100000001ull);
    c->a.e = A(0);
    c->sp.e += 4; /* "ret $4": the return address itself is popped by the caller of the handler */
}

static void get_persona_name(Cpu *c) {
    static u32 s;
    if (!s) { s = heap_alloc(8, 16); strcpy((char *)host_ptr(s), "Player"); }
    c->a.e = s;
}

static u32 interface(const char *name) {
    enum { METHODS = 96 };
    u32 object = heap_alloc(4, 16), table = heap_alloc(4 * METHODS, 16);
    for (int i = 0; i < METHODS; i++) {
        char label[64];
        snprintf(label, sizeof label, "%s method %d", name, i);
        int id = i == 2 && !strcmp(name, "SteamUser"); /* ISteamUser::GetSteamID */
        int persona = i == 0 && !strcmp(name, "SteamFriends"); /* ISteamFriends::GetPersonaName */
        wr32(table + 4 * i, fake_function(label, id ? get_steam_id : persona ? get_persona_name : method));
    }
    wr32(object, table);
    return object;
}
#define INTERFACE(name) IMP(name) { static u32 o; if (!o) o = interface(#name); RET(o); }
INTERFACE(SteamApps) INTERFACE(SteamFriends) INTERFACE(SteamMatchmaking) INTERFACE(SteamNetworking)
INTERFACE(SteamUser) INTERFACE(SteamUserStats) INTERFACE(SteamUtils)
IMP(SteamAPI_RestartAppIfNecessary) { RET(0); }
IMP(SteamAPI_Init) { RET(1); }
#define NOTHING(name) IMP(name) { (void)c; }
NOTHING(SteamAPI_Shutdown) NOTHING(SteamAPI_RunCallbacks) NOTHING(SteamAPI_RegisterCallback)
NOTHING(SteamAPI_UnregisterCallback) NOTHING(SteamAPI_RegisterCallResult) NOTHING(SteamAPI_UnregisterCallResult)
