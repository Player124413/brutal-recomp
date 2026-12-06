/* FNV-1a over words. With canon, every NaN pattern counts as the same value. */
static u64 mix(u64 h, const void *p, u32 n, int canon) {
    for (u32 i = 0; i < n; i += 4) {
        u32 w; memcpy(&w, (const u8 *)p + i, 4);
        if (canon && (w & 0x7fffffff) > 0x7f800000) w = 0x7fc00000;
        h = (h ^ w) * 0x100000001b3ull;
    }
    return h;
}
static u64 state_hash(const Cpu *c, int canon) {
    u64 h = 0xcbf29ce484222325ull;
    const Reg *r[] = {&c->a, &c->c, &c->d, &c->bx, &c->sp, &c->bp, &c->si, &c->di};
    for (int i = 0; i < 8; i++) h = mix(h, &r[i]->e, 4, 0);
    h = mix(h, c->x, 128, canon);
    h = mix(h, &c->top, 4, 0);
    for (int i = 0; i < 8; i++) {
        double v = c->st[i];
        if (canon && v != v) v = 12345.678; /* any NaN */
        h = mix(h, &v, 8, 0);
    }
    for (int i = 0; i < nregions; i++) h = mix(h, GPTR(regions[i].addr), regions[i].size, canon);
    return h;
}
