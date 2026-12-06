/* Reproducible random state per (function, seed). Needs regions.h, writable(),
   State g_in, DATA_*, STACK_* and RET_ADDR. */
/* ---- random state ---- */
static u64 seed;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed >> 16; }
static u32 rnd_word(void) {
    union { float f; u32 u; } v;
    switch (rnd() % 8) {
    case 0: case 1: case 2: return DATA_ADDR + DATA_SIZE / 4 + (rnd() % (DATA_SIZE / 2) & ~15u);
    case 3: return rnd() % 8;
    case 4: return rnd();
    default: v.f = ((int)(rnd() % 20001) - 10000) / 100.0f; return v.u;
    }
}
static void fill(u8 *p, u32 n) { for (u32 i = 0; i < n; i += 4) { u32 v = rnd_word(); memcpy(p + i, &v, 4); } }

static u32 stack_arg_base = STACK_ADDR + STACK_SIZE - 0x400;

static void prepare(u32 fn, int s) {
    seed = ((u64)fn << 20) ^ (s + 1) * 0x9e3779b97f4a7c15ull;
    for (int i = 0; i < 8; i++) rnd();
    Region *data = &regions[nregions - 2], *stack = &regions[nregions - 1];
    for (int i = 0; i < nregions; i++) writable(regions[i].init, regions[i].size, 1);
    fill(data->init, data->size);
    fill(stack->init, stack->size);
    for (int i = 0; i < 8; i++)
        g_in.r[i] = DATA_ADDR + DATA_SIZE / 4 + (rnd() % (DATA_SIZE / 2) & ~15u);
    if (s & 1) { g_in.r[0] = rnd_word(); g_in.r[1] = rnd_word(); g_in.r[2] = rnd_word(); }
    g_in.r[4] = stack_arg_base - 4; /* 16-byte aligned arguments */
    u32 ret = RET_ADDR;
    memcpy(stack->init + (g_in.r[4] - STACK_ADDR), &ret, 4);
    fill(g_in.xmm, sizeof g_in.xmm);
    for (int i = 0; i < nregions; i++) writable(regions[i].init, regions[i].size, 0);
}
static void reset(void) {
    for (int i = 0; i < nregions; i++)
        memcpy(GPTR(regions[i].addr), regions[i].init, regions[i].size);
}
