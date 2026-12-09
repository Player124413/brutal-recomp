"""Instruction translation: capstone x86-32 instructions -> C."""
import re

from capstone import x86 as X


class Unsupported(Exception):
    pass


R32 = {"eax": "c->a.e", "ecx": "c->c.e", "edx": "c->d.e", "ebx": "c->bx.e",
       "esp": "c->sp.e", "ebp": "c->bp.e", "esi": "c->si.e", "edi": "c->di.e"}
REGS = dict(R32)
for _n, _f in (("a", "a"), ("c", "c"), ("d", "d"), ("b", "bx")):
    REGS[_n + "x"] = f"c->{_f}.x"
    REGS[_n + "l"] = f"c->{_f}.b.l"
    REGS[_n + "h"] = f"c->{_f}.b.h"
for _n in ("sp", "bp", "si", "di"):
    REGS[_n] = f"c->{_n}.x"

CC = {"o": "of", "no": "!of", "b": "cf", "ae": "!cf", "e": "zf", "ne": "!zf",
      "be": "(cf|zf)", "a": "!(cf|zf)", "s": "sf", "ns": "!sf", "p": "pf", "np": "!pf",
      "l": "(sf!=of)", "ge": "(sf==of)", "le": "(zf|(sf!=of))", "g": "(!zf&(sf==of))"}


class Ctx:
    def __init__(self, binary, func, ins):
        self.binary, self.func, self.ins = binary, func, ins
        self.name = ins.reg_name

    def fail(self, why=None):
        raise Unsupported(f"{why or 'insn ' + self.ins.mnemonic} @{self.ins.address:08x}")

    def addr(self, op):
        m = op.mem
        parts = []
        if m.segment == X.X86_REG_GS:
            parts.append("c->gs")
            self.func.host_only = True
        elif m.segment == X.X86_REG_FS:
            self.fail("fs: segment")
        for reg, scale in ((m.base, 1), (m.index, m.scale)):
            if reg:
                r = self.name(reg)
                if r == "eiz":
                    continue
                if r not in R32:
                    self.fail("16-bit addressing")
                parts.append(R32[r] + (f"*{scale}u" if scale != 1 else ""))
        if m.disp or not parts:
            parts.append(f"0x{m.disp & 0xffffffff:x}u")
        return "(u32)(" + "+".join(parts) + ")"

    def reg(self, op):
        r = self.name(op.reg)
        if r not in REGS:
            self.fail(f"register {r[:3]}")
        return REGS[r]

    def read(self, op, size=None):
        n = (size or op.size) * 8
        if op.type == X.X86_OP_REG:
            return self.reg(op)
        if op.type == X.X86_OP_IMM:
            return f"(u{n})0x{op.imm & ((1 << n) - 1):x}u"
        if n not in (8, 16, 32, 64):
            self.fail(f"{n}-bit integer operand")
        return f"rd{n}({self.addr(op)})"

    def write(self, op, value):
        if op.type == X.X86_OP_REG:
            return f"{self.reg(op)} = {value};"
        return f"wr{op.size * 8}({self.addr(op)}, {value});"


def zsp(n):
    return f"zf = r == 0; sf = r >> {n - 1}; pf = parity8(r);"


def integer(x, m, ops):
    """Integer instructions; returns C or None."""
    if m in ("rdtsc", "cpuid"):
        x.func.host_only = True
    if m.startswith("prefetch"):
        return ";"
    if not ops:
        return {"cdq": "c->d.e = (s32)c->a.e >> 31;",
                "cwde": "c->a.e = (s16)c->a.x;",
                "cbw": "c->a.x = (s8)c->a.b.l;",
                "cwd": "c->d.x = (s16)c->a.x >> 15;",
                "leave": "c->sp.e = c->bp.e; c->bp.e = pop32(c);",
                "nop": ";", "cld": ";", "wait": ";", "pause": ";",
                "mfence": "__atomic_thread_fence(__ATOMIC_SEQ_CST);",
                "lfence": "__atomic_thread_fence(__ATOMIC_ACQUIRE);",
                "sfence": "__atomic_thread_fence(__ATOMIC_RELEASE);",
                "rdtsc": "guest_rdtsc(c);", "cpuid": "guest_cpuid(c);",
                "sahf": "{u8 h = c->a.b.h; cf = h & 1; pf = (h >> 2) & 1; zf = (h >> 6) & 1; sf = h >> 7;}",
                "lahf": "c->a.b.h = cf | 2 | (pf << 2) | (zf << 6) | (sf << 7);",
                "clc": "cf = 0;", "stc": "cf = 1;", "cmc": "cf ^= 1;"}.get(m)
    n = ops[0].size * 8
    T, S = f"u{n}", f"s{n}"
    a = ops[0]

    if m in ("mov", "movzx"):
        return x.write(a, x.read(ops[1]))
    if m == "movsx":
        return x.write(a, f"({T})({S})(s{ops[1].size * 8}){x.read(ops[1])}")
    if m == "lea":
        return x.write(a, x.addr(ops[1]))
    if m == "nop":
        return ";"
    if m == "push":
        if n != 32 and a.type != X.X86_OP_IMM:
            x.fail("16-bit push")
        return f"{{u32 v = {x.read(a, 4)}; push32(c, v);}}"
    if m == "pop":
        if a.type == X.X86_OP_MEM:
            return f"{{u32 v = pop32(c); {x.write(a, 'v')}}}"
        return x.write(a, "pop32(c)")
    if m == "xchg":
        mem = [i for i, o in enumerate(ops) if o.type == X.X86_OP_MEM]
        if mem:  # always atomic on x86
            o, r = ops[mem[0]], ops[1 - mem[0]]
            return x.write(r, f"__atomic_exchange_n(({T} *)GPTR({x.addr(o)}), {x.read(r)}, __ATOMIC_SEQ_CST)")
        return f"{{{T} p = {x.read(a)}, q = {x.read(ops[1])}; {x.write(a, 'q')} {x.write(ops[1], 'p')}}}"

    if m in ("add", "adc", "sub", "sbb", "cmp", "and", "or", "xor", "test", "xadd"):
        q = x.read(ops[1], a.size)
        if x.locked and m not in ("cmp", "test"):
            if m in ("adc", "sbb"):
                x.fail(f"lock {m}")
            fetch = {"add": "add", "xadd": "add", "sub": "sub", "and": "and", "or": "or", "xor": "xor"}[m]
            head = (f"{{{T} q = {q}; {T} p = __atomic_fetch_{fetch}(({T} *)GPTR({x.addr(a)}), q, "
                    f"__ATOMIC_SEQ_CST); ")
        else:
            head = f"{{{T} p = {x.read(a)}, q = {q}; "
        if m in ("add", "adc", "xadd"):
            carry = "cf" if m == "adc" else "0"
            body = (f"u64 w = (u64)p + q + {carry}; {T} r = w; cf = w >> {n}; "
                    f"of = (({T})(~(p ^ q) & (p ^ r))) >> {n - 1}; ")
        elif m in ("sub", "sbb", "cmp"):
            borrow = "cf" if m == "sbb" else "0"
            body = (f"{T} r = p - q - {borrow}; cf = (u64)p < (u64)q + {borrow}; "
                    f"of = (({T})((p ^ q) & (p ^ r))) >> {n - 1}; ")
        else:
            o = {"and": "&", "test": "&", "or": "|", "xor": "^"}[m]
            body = f"{T} r = p {o} q; cf = of = 0; "
        body += zsp(n)
        if m == "xadd":
            body += f" {x.write(ops[1], 'p')}"
        if m not in ("cmp", "test") and not x.locked:
            body += " " + x.write(a, "r")
        return head + body + "}"
    if m in ("inc", "dec"):
        o, edge = ("+", f"r == ({T})(1u << {n - 1})") if m == "inc" else ("-", f"p == ({T})(1u << {n - 1})")
        if x.locked:
            fetch = "add" if m == "inc" else "sub"
            return (f"{{{T} p = __atomic_fetch_{fetch}(({T} *)GPTR({x.addr(a)}), 1, __ATOMIC_SEQ_CST), "
                    f"r = p {o} 1; of = {edge}; {zsp(n)}}}")
        return f"{{{T} p = {x.read(a)}, r = p {o} 1; of = {edge}; {zsp(n)} {x.write(a, 'r')}}}"
    if x.locked and m in ("neg", "not", "bts", "btr", "btc"):
        x.fail(f"lock {m}")
    if m == "neg":
        return (f"{{{T} p = {x.read(a)}, r = 0 - p; cf = p != 0; of = p == ({T})(1u << {n - 1}); "
                f"{zsp(n)} {x.write(a, 'r')}}}")
    if m == "not":
        return x.write(a, f"~{x.read(a)}")

    if m in ("shl", "sal", "shr", "sar", "rol", "ror"):
        count = x.read(ops[1]) if len(ops) > 1 else "1"
        head = f"{{u32 k = ({count}) & 31; if (k) {{{T} p = {x.read(a)}; "
        if m in ("shl", "sal"):
            body = (f"{T} r = (u64)p << k; cf = k <= {n} ? ((u64)p >> ({n} - k)) & 1 : 0; "
                    f"of = (r >> {n - 1}) ^ cf; {zsp(n)}")
        elif m == "shr":
            body = f"{T} r = (u64)p >> k; cf = ((u64)p >> (k - 1)) & 1; of = p >> {n - 1}; {zsp(n)}"
        elif m == "sar":
            body = f"{T} r = (s64)({S})p >> k; cf = ((s64)({S})p >> (k - 1)) & 1; of = 0; {zsp(n)}"
        else:
            j = f"(k % {n})"
            if m == "rol":
                body = (f"{T} r = ((u64)p << {j}) | ((u64)p >> ({n} - {j})); cf = r & 1; "
                        f"of = (r >> {n - 1}) ^ cf;")
            else:
                body = (f"{T} r = ((u64)p >> {j}) | ((u64)p << ({n} - {j})); cf = r >> {n - 1}; "
                        f"of = ((r >> {n - 1}) ^ (r >> {n - 2})) & 1;")
        return head + body + " " + x.write(a, "r") + "}}"
    if m in ("shld", "shrd"):
        if n != 32:
            x.fail("16-bit double shift")
        expr = "(p << k) | (q >> (32 - k))" if m == "shld" else "(p >> k) | (q << (32 - k))"
        carry = "(p >> (32 - k)) & 1" if m == "shld" else "(p >> (k - 1)) & 1"
        return (f"{{u32 k = ({x.read(ops[2])}) & 31; if (k) {{u32 p = {x.read(a)}, q = {x.read(ops[1])}; "
                f"u32 r = {expr}; cf = {carry}; of = (r ^ p) >> 31; {zsp(32)} {x.write(a, 'r')}}}}}")

    if m in ("mul", "imul") and len(ops) == 1:
        ext = "u" if m == "mul" else "s"
        wide = f"{ext}64"
        src = f"({ext}{n}){x.read(a)}"
        acc = {8: "c->a.b.l", 16: "c->a.x", 32: "c->a.e"}[n]
        store = {8: "c->a.x = w;", 16: "c->a.x = w; c->d.x = (u64)w >> 16;",
                 32: "c->a.e = w; c->d.e = (u64)w >> 32;"}[n]
        return (f"{{{wide} w = ({wide})({ext}{n}){acc} * ({wide}){src}; "
                f"cf = of = w != ({wide})({ext}{n})w; {store}}}")
    if m == "imul":
        p, q = (ops[0], ops[1]) if len(ops) == 2 else (ops[1], ops[2])
        return (f"{{s64 w = (s64)({S}){x.read(p)} * ({S}){x.read(q, a.size)}; "
                f"cf = of = w != ({S})w; {x.write(a, f'({T})w')}}}")
    if m in ("div", "idiv"):
        ext = "u" if m == "div" else "s"
        hi = {8: "c->a.x", 16: "(((u32)c->d.x << 16) | c->a.x)",
              32: "(((u64)c->d.e << 32) | c->a.e)"}[n]
        store = {8: "c->a.b.l = quo; c->a.b.h = rem;", 16: "c->a.x = quo; c->d.x = rem;",
                 32: "c->a.e = quo; c->d.e = rem;"}[n]
        wide = {8: 16, 16: 32, 32: 64}[n]
        trap = f"guest_trap(c, 0x{x.ins.address:x}u);"
        bad = "!d"
        if m == "idiv":  # INT_MIN / -1 would fault on the host
            bad += f" || (d == -1 && (u{wide})v == (u{wide})((u64)1 << {wide - 1}))"
        return (f"{{{ext}{n} d = {x.read(a)}; {ext}{wide} v = ({ext}{wide}){hi}; "
                f"if ({bad}) {trap} {ext}{wide} quo = v / d, rem = v % d; "
                f"if (quo != ({ext}{n})quo) {trap} {store}}}")

    if m in ("bsf", "bsr"):
        e = "__builtin_ctz(q)" if m == "bsf" else "31 - __builtin_clz(q)"
        return f"{{u32 q = {x.read(ops[1])}; zf = q == 0; if (q) {x.write(a, e)}}}"
    if m == "bswap":
        return x.write(a, f"__builtin_bswap32({x.read(a)})")
    if m in ("bt", "bts", "btr", "btc"):
        if a.type == X.X86_OP_MEM and ops[1].type != X.X86_OP_IMM:
            # the register index reaches beyond the operand
            s = (f"{{s32 i = (s32){x.read(ops[1])}; u32 e = {x.addr(a)} + (u32)((i >> {n.bit_length() - 1}) * {n // 8}); "
                 f"u32 k = i & {n - 1}; {T} p = rd{n}(e); cf = (p >> k) & 1; ")
            store = f"wr{n}(e, %s);"
        else:
            s = f"{{u32 k = ({x.read(ops[1])}) & {n - 1}; {T} p = {x.read(a)}; cf = (p >> k) & 1; "
            store = None
        if m != "bt":
            o = {"bts": "p | (1u << k)", "btr": "p & ~(1u << k)", "btc": "p ^ (1u << k)"}[m]
            s += store % o if store else x.write(a, o)
        return s + "}"
    if m == "cmpxchg8b":
        return (f"{{u64 want = ((u64)c->d.e << 32) | c->a.e; "
                f"zf = guest_cas64({x.addr(a)}, &want, ((u64)c->c.e << 32) | c->bx.e); "
                f"if (!zf) {{c->a.e = want; c->d.e = want >> 32;}}}}")
    if m == "cmpxchg":
        acc = {8: "c->a.b.l", 16: "c->a.x", 32: "c->a.e"}[n]
        if x.locked:
            return (f"{{{T} q = {acc}, p = q; zf = __atomic_compare_exchange_n(({T} *)GPTR({x.addr(a)}), &p, "
                    f"{x.read(ops[1])}, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); {T} r = q - p; cf = q < p; "
                    f"of = (({T})((q ^ p) & (q ^ r))) >> {n - 1}; sf = r >> {n - 1}; pf = parity8(r); "
                    f"{acc} = p;}}")
        return (f"{{{T} p = {x.read(a)}, q = {acc}; {T} r = q - p; cf = q < p; "
                f"of = (({T})((q ^ p) & (q ^ r))) >> {n - 1}; {zsp(n)} "
                f"if (zf) {{{x.write(a, x.read(ops[1]))}}} else {acc} = p;}}")
    if m.startswith("set") and m[3:] in CC:
        return x.write(a, CC[m[3:]])
    if m.startswith("cmov") and m[4:] in CC:
        return f"{{{T} v = {x.read(ops[1])}; if ({CC[m[4:]]}) {x.write(a, 'v')}}}"
    return None


def string_op(x, parts):
    rep = parts[0] if len(parts) > 1 else ""
    op = parts[-1]
    base, w = op[:-1], {"b": 1, "w": 2, "d": 4}.get(op[-1])
    if base not in ("movs", "stos", "scas", "cmps", "lods") or not w:
        return None
    if any(o.type == X.X86_OP_REG and x.name(o.reg).startswith("xmm") for o in x.ins.operands):
        return None
    n = w * 8
    acc = {1: "c->a.b.l", 2: "c->a.x", 4: "c->a.e"}[w]

    def cmp(p, q):
        return (f"{{u{n} p = {p}, q = {q}, r = p - q; cf = p < q; "
                f"of = ((u{n})((p ^ q) & (p ^ r))) >> {n - 1}; {zsp(n)}}}")

    step = {
        "movs": f"wr{n}(c->di.e, rd{n}(c->si.e)); c->si.e += {w}; c->di.e += {w};",
        "stos": f"wr{n}(c->di.e, {acc}); c->di.e += {w};",
        "lods": f"{acc} = rd{n}(c->si.e); c->si.e += {w};",
        "scas": cmp(acc, f"rd{n}(c->di.e)") + f" c->di.e += {w};",
        "cmps": cmp(f"rd{n}(c->si.e)", f"rd{n}(c->di.e)") + f" c->si.e += {w}; c->di.e += {w};",
    }[base]
    if not rep:
        return step
    stop = ""
    if base in ("scas", "cmps"):
        stop = "if (!zf) break;" if rep in ("repe", "repz", "rep") else "if (zf) break;"
    return f"while (c->c.e) {{{step} c->c.e--; {stop}}}"


# ---- x87, decoded from the opcode bytes to avoid syntax ambiguities ----
ARITH = ["{a} + {b}", "{a} * {b}", None, None, "{a} - {b}", "{b} - {a}", "{a} / {b}", "{b} / {a}"]


def x87(x):
    code = bytes(x.ins.bytes)
    i = 0
    while code[i] in (0x66, 0x67, 0x2e, 0x36, 0x3e, 0x26, 0x64, 0x65, 0x9b):
        i += 1
    if i >= len(code) - 1 or not 0xd8 <= code[i] <= 0xdf:
        return None
    op, mrm = code[i], code[i + 1]
    x.func.x87 = True
    reg, k = (mrm >> 3) & 7, mrm & 7
    if mrm < 0xc0:
        mem = next(o for o in x.ins.operands if o.type == X.X86_OP_MEM)
        a = x.addr(mem)
        if op in (0xd8, 0xda, 0xdc, 0xde):
            src = {0xd8: f"(fp_t)rdf32({a})", 0xdc: f"(fp_t)rdf64({a})",
                   0xda: f"(fp_t)(s32)rd32({a})", 0xde: f"(fp_t)(s16)rd16({a})"}[op]
            if reg in (2, 3):
                return f"fcompare(c, ST(0), {src});" + (" fpop(c);" if reg == 3 else "")
            return f"{{fp_t s = {src}; ST(0) = {ARITH[reg].format(a='ST(0)', b='s')};}}"
        load = {(0xd9, 0): f"ldf32({a})", (0xdd, 0): f"ldf64({a})", (0xdb, 5): f"rdf80({a})",
                (0xdb, 0): f"(s32)rd32({a})", (0xdf, 0): f"(s16)rd16({a})",
                (0xdf, 5): f"(s64)rd64({a})"}.get((op, reg))
        if load:
            return f"fpush(c, {load});"
        store = {(0xd9, 2): ("wrf32({a}, (float)ST(0));", 0), (0xd9, 3): ("wrf32({a}, (float)ST(0));", 1),
                 (0xdd, 2): ("wrf64({a}, (double)ST(0));", 0), (0xdd, 3): ("wrf64({a}, (double)ST(0));", 1),
                 (0xdb, 7): ("wrf80({a}, ST(0));", 1),
                 (0xdb, 1): ("wr32({a}, to_i32(FPF(trunc)(ST(0))));", 1),
                 (0xdb, 2): ("wr32({a}, to_i32(fround(c, ST(0))));", 0),
                 (0xdb, 3): ("wr32({a}, to_i32(fround(c, ST(0))));", 1),
                 (0xdd, 1): ("wr64({a}, to_i64(FPF(trunc)(ST(0))));", 1),
                 (0xdf, 1): ("wr16({a}, to_i16(FPF(trunc)(ST(0))));", 1),
                 (0xdf, 2): ("wr16({a}, to_i16(fround(c, ST(0))));", 0),
                 (0xdf, 3): ("wr16({a}, to_i16(fround(c, ST(0))));", 1),
                 (0xdf, 7): ("wr64({a}, to_i64(fround(c, ST(0))));", 1),
                 (0xd9, 5): ("c->fcw = rd16({a});", 0), (0xd9, 7): ("wr16({a}, c->fcw);", 0),
                 (0xdd, 7): ("wr16({a}, fstatus(c));", 0)}.get((op, reg))
        if store:
            return store[0].format(a=a) + (" fpop(c);" if store[1] else "")
        x.fail("x87 environment instruction")

    s = f"ST({k})"
    if op == 0xd8:
        if reg in (2, 3):
            return f"fcompare(c, ST(0), {s});" + (" fpop(c);" if reg == 3 else "")
        return f"ST(0) = {ARITH[reg].format(a='ST(0)', b=s)};"
    if op in (0xdc, 0xde):
        if op == 0xde and mrm == 0xd9:
            return "fcompare(c, ST(0), ST(1)); fpop(c); fpop(c);"
        if reg in (2, 3):
            x.fail()
        # destination is ST(i); the sub/div encodings are mirrored here
        r = reg ^ 1 if reg >= 4 else reg
        return f"{s} = {ARITH[r].format(a=s, b='ST(0)')};" + (" fpop(c);" if op == 0xde else "")
    if op == 0xd9:
        if reg == 0:
            return f"{{fp_t v = {s}; fpush(c, v);}}"
        if reg == 1:
            return f"{{fp_t v = ST(0); ST(0) = {s}; {s} = v;}}"
        const = {0xe8: "1", 0xe9: "3.321928094887362347870319429489L", 0xea: "1.442695040888963407359924681002L",
                 0xeb: "3.141592653589793238462643383280L", 0xec: "0.301029995663981195213738894724L",
                 0xed: "0.693147180559945309417232121458L", 0xee: "0"}
        if mrm in const:
            return f"fpush(c, (fp_t){const[mrm]});"
        t = {0xd0: ";", 0xe0: "ST(0) = -ST(0);", 0xe1: "ST(0) = FPF(fabs)(ST(0));",
             0xe4: "fcompare(c, ST(0), 0);",
             0xf0: "ST(0) = FPF(expm1)(ST(0) * (fp_t)0.693147180559945309417232121458L);",
             0xf1: "ST(1) = ST(1) * FPF(log2)(ST(0)); fpop(c);",
             0xf2: "ST(0) = FPF(tan)(ST(0)); fpush(c, 1); c->fsw &= ~0x400;",
             0xf3: "ST(1) = FPF(atan2)(ST(1), ST(0)); fpop(c);",
             0xf8: "ST(0) = FPF(fmod)(ST(0), ST(1)); c->fsw &= ~0x400;",
             0xfa: "ST(0) = FPF(sqrt)(ST(0));",
             0xfb: "{fp_t v = ST(0); ST(0) = FPF(sin)(v); fpush(c, FPF(cos)(v)); c->fsw &= ~0x400;}",
             0xfc: "ST(0) = fround(c, ST(0));",
             0xfd: "ST(0) = FPF(scalbn)(ST(0), (int)FPF(trunc)(ST(1)));",
             0xfe: "ST(0) = FPF(sin)(ST(0)); c->fsw &= ~0x400;",
             0xff: "ST(0) = FPF(cos)(ST(0)); c->fsw &= ~0x400;"}.get(mrm)
        if t:
            return t
    if op in (0xda, 0xdb) and reg < 4:
        cond = ["cf", "zf", "(cf|zf)", "pf"][reg]
        if op == 0xdb:
            cond = "!" + cond
        return f"if ({cond}) ST(0) = {s};"
    if op == 0xda and mrm == 0xe9:
        return "fcompare(c, ST(0), ST(1)); fpop(c); fpop(c);"
    if op in (0xdb, 0xdf) and reg in (5, 6):
        t = (f"{{fp_t v = {s}; int u = isunordered(ST(0), v); zf = u || ST(0) == v; pf = u; "
             f"cf = u || ST(0) < v; of = sf = 0;}}")
        return t + (" fpop(c);" if op == 0xdf else "")
    if op == 0xdb and mrm == 0xe2:
        return "c->fsw &= 0x7f00;"
    if op == 0xdd:
        if reg == 0:
            return ";"
        if reg == 2:
            return f"{s} = ST(0);"
        if reg == 3:
            return f"{s} = ST(0); fpop(c);"
        if reg in (4, 5):
            return f"fcompare(c, ST(0), {s});" + (" fpop(c);" if reg == 5 else "")
    if op == 0xdf and mrm == 0xe0:
        return "c->a.x = fstatus(c);"
    x.fail()


# ---- SSE ----
def sse(x, m, ops):
    to_gpr = m in ("cvttss2si", "cvttsd2si", "cvtss2si", "cvtsd2si")
    if not to_gpr and not any(o.type == X.X86_OP_REG and x.name(o.reg).startswith("xmm") for o in ops):
        return None
    x.func.sse = True

    def isx(o):
        return o.type == X.X86_OP_REG and x.name(o.reg).startswith("xmm")

    def X_(o):
        return f"c->x[{x.name(o.reg)[3:]}]"

    def full(o):
        return X_(o) if isx(o) else f"rd128({x.addr(o)})"

    def lane(o, kind):
        if isx(o):
            return X_(o) + {"f": ".f[0]", "df": ".df[0]", "d": ".d[0]", "q": ".q[0]"}[kind]
        return {"f": "rdf32", "df": "rdf64", "d": "rd32", "q": "rd64"}[kind] + f"({x.addr(o)})"

    a, b = ops[0], ops[1] if len(ops) > 1 else None
    if m in ("movaps", "movups", "movapd", "movupd", "movdqa", "movdqu", "movntps", "movntdq", "lddqu"):
        return f"{X_(a)} = {full(b)};" if isx(a) else f"wr128({x.addr(a)}, {X_(b)});"
    if m in ("movss", "movsd"):
        k, w = ("d", "wr32") if m == "movss" else ("q", "wr64")
        if not isx(a):
            return f"{w}({x.addr(a)}, {lane(b, k)});"
        if isx(b):
            return f"{X_(a)}.{k}[0] = {X_(b)}.{k}[0];"
        return f"{{Xmm t = {{0}}; t.{k}[0] = {lane(b, k)}; {X_(a)} = t;}}"
    if m in ("movd", "movq"):
        k = "d" if m == "movd" else "q"
        if isx(a):
            src = lane(b, k) if isx(b) or b.type == X.X86_OP_MEM else x.read(b)
            return f"{{Xmm t = {{0}}; t.{k}[0] = {src}; {X_(a)} = t;}}"
        if a.type == X.X86_OP_REG:
            return x.write(a, f"{X_(b)}.{k}[0]")
        return f"wr{32 if k == 'd' else 64}({x.addr(a)}, {X_(b)}.{k}[0]);"
    if m in ("movlps", "movlpd", "movhps", "movhpd"):
        i = 1 if m[3] == "h" else 0
        return f"{X_(a)}.q[{i}] = rd64({x.addr(b)});" if isx(a) else f"wr64({x.addr(a)}, {X_(b)}.q[{i}]);"
    if m == "movhlps":
        return f"{X_(a)}.q[0] = {X_(b)}.q[1];"
    if m == "movlhps":
        return f"{X_(a)}.q[1] = {X_(b)}.q[0];"
    if m == "movmskps":
        s = X_(b)
        return x.write(a, f"({s}.d[0] >> 31) | ({s}.d[1] >> 31) << 1 | ({s}.d[2] >> 31) << 2 | ({s}.d[3] >> 31) << 3")

    ar = {"add": "NANFIRST(p, p + q)", "sub": "p - q", "mul": "NANFIRST(p, p * q)", "div": "p / q",
          "min": "p < q ? p : q", "max": "p > q ? p : q"}
    base, suf = m[:-2], m[-2:]
    if (base in ar or base == "sqrt") and suf in ("ss", "sd", "ps", "pd"):
        kind, T, root = ("f", "float", "sqrtf") if suf[1] == "s" else ("df", "double", "sqrt")
        expr = ar.get(base, f"{root}(q)")
        if suf[0] == "s":
            return f"{{{T} p = {X_(a)}.{kind}[0], q = {lane(b, kind)}; (void)p; {X_(a)}.{kind}[0] = {expr};}}"
        n = 4 if suf == "ps" else 2
        d, v, bits, mask = X_(a), "v" + kind, ("vd", "v4u") if n == 4 else ("vq", "v2q"), None
        if base in ("add", "mul"):  # whole-register vector operations (VNAN: lane by lane in the difftest)
            return f"{{Xmm s = {full(b)}; VNAN({d}, s, {n}, {kind}, {'+' if base == 'add' else '*'});}}"
        if base in ("sub", "div"):
            return f"{{Xmm s = {full(b)}; {d}.{v} = {d}.{v} {'-' if base == 'sub' else '/'} s.{v};}}"
        if base in ("min", "max"):  # p < q ? p : q, so q when unordered
            vb, M = bits
            return (f"{{Xmm s = {full(b)}, t = {d}; {M} m = ({M})(t.{v} {'<' if base == 'min' else '>'} s.{v}); "
                    f"{d}.{vb} = (t.{vb} & m) | (s.{vb} & ~m);}}")
        return (f"{{Xmm s = {full(b)}; for (int i = 0; i < {n}; i++) {{{T} p = {X_(a)}.{kind}[i], "
                f"q = s.{kind}[i]; (void)p; {X_(a)}.{kind}[i] = {expr};}}}}")
    logic = {"andps": "p & q", "andpd": "p & q", "pand": "p & q", "andnps": "~p & q", "andnpd": "~p & q",
             "pandn": "~p & q", "orps": "p | q", "orpd": "p | q", "por": "p | q",
             "xorps": "p ^ q", "xorpd": "p ^ q", "pxor": "p ^ q"}
    if m in logic:
        e = logic[m].replace("p", "t.vq").replace(" q", " s.vq")
        return f"{{Xmm t = {X_(a)}, s = {full(b)}; {X_(a)}.vq = {e};}}"
    if m in ("rcpps", "rsqrtps", "rcpss", "rsqrtss"):  # the CPU only approximates these
        x.func.host_only = True
        e = "1.0f / q" if m[:3] == "rcp" else "1.0f / sqrtf(q)"
        n = 4 if m[-2:] == "ps" else 1
        return (f"{{Xmm s = {full(b) if n == 4 else '{0}'}; " + ("" if n == 4 else f"s.f[0] = {lane(b, 'f')}; ") +
                f"for (int i = 0; i < {n}; i++) {{float q = s.f[i]; {X_(a)}.f[i] = {e};}}}}")
    if m == "paddb":
        return f"{{Xmm s = {full(b)}; for (int i = 0; i < 16; i++) {X_(a)}.b[i] += s.b[i];}}"
    if m == "cvtpd2ps":
        return (f"{{Xmm s = {full(b)}, r = {{{{0}}}}; r.f[0] = (float)s.df[0]; r.f[1] = (float)s.df[1]; "
                f"{X_(a)} = r;}}")
    lanes = {"paddd": "t.vd + s.vd", "psubd": "t.vd - s.vd", "pcmpeqd": "(v4u)(t.vd == s.vd)",
             "pcmpgtd": "(v4u)(t.vi > s.vi)"}
    if m in lanes:
        return f"{{Xmm t = {X_(a)}, s = {full(b)}; {X_(a)}.vd = {lanes[m]};}}"
    if m in ("pslld", "psrld", "psrad") and b.type == X.X86_OP_IMM:
        k = b.imm & 0xff
        d = X_(a)
        if m == "psrad":
            return f"{d}.vi = {d}.vi >> {min(k, 31)};"
        if k >= 32:
            return f"{d}.vd = {d}.vd ^ {d}.vd;"
        return f"{d}.vd = {d}.vd {'<<' if m == 'pslld' else '>>'} {k};"
    if m in ("shufps", "pshufd"):
        k = ops[2].imm
        i = [k & 3, (k >> 2) & 3, 4 + ((k >> 4) & 3), 4 + ((k >> 6) & 3)]
        if m == "pshufd":
            i = [j & 3 for j in i]
            return f"{{Xmm s = {full(b)}; {X_(a)}.vd = __builtin_shuffle(s.vd, (v4u){{{', '.join(map(str, i))}}});}}"
        return (f"{{Xmm t = {X_(a)}, s = {full(b)}; "
                f"{X_(a)}.vd = __builtin_shuffle(t.vd, s.vd, (v4u){{{', '.join(map(str, i))}}});}}")
    if m in ("unpcklps", "punpckldq", "unpckhps", "punpckhdq"):
        o = 2 if m in ("unpckhps", "punpckhdq") else 0
        return (f"{{Xmm t = {X_(a)}, s = {full(b)}; "
                f"{X_(a)}.vd = __builtin_shuffle(t.vd, s.vd, (v4u){{{o}, {4 + o}, {o + 1}, {5 + o}}});}}")
    unpack = {"punpcklbw": ("b", 8, 0), "punpckhbw": ("b", 8, 8),
              "punpcklwd": ("w", 4, 0), "punpckhwd": ("w", 4, 4)}
    if m in unpack:
        k, count, o = unpack[m]
        return (f"{{Xmm t = {X_(a)}, s = {full(b)}, r; for (int i = 0; i < {count}; i++) "
                f"{{r.{k}[2 * i] = t.{k}[i + {o}]; r.{k}[2 * i + 1] = s.{k}[i + {o}];}} {X_(a)} = r;}}")
    if m in ("unpcklpd", "punpcklqdq"):
        return f"{{u64 v = {lane(b, 'q')}; {X_(a)}.q[1] = v;}}"
    preds = {"eq": "p == q", "lt": "p < q", "le": "p <= q", "unord": "isunordered(p, q)",
             "neq": "!(p == q)", "nlt": "!(p < q)", "nle": "!(p <= q)", "ord": "!isunordered(p, q)"}
    if m.startswith("cmp") and m[3:-2] in preds:
        e = preds[m[3:-2]]
        kind, T, bits, f = ("f", "float", "d", "~0u") if m[-1] == "s" else ("df", "double", "q", "~0ull")
        if m[-2] == "s":
            return f"{{{T} p = {X_(a)}.{kind}[0], q = {lane(b, kind)}; {X_(a)}.{bits}[0] = {e} ? {f} : 0;}}"
        v, vb, M = ("vf", "vd", "v4u") if kind == "f" else ("vdf", "vq", "v2q")
        p, q = f"t.{v}", f"s.{v}"
        un = f"(({M})({p} != {p}) | ({M})({q} != {q}))"
        ve = {"eq": f"({M})({p} == {q})", "lt": f"({M})({p} < {q})", "le": f"({M})({p} <= {q})", "unord": un,
              "neq": f"~({M})({p} == {q})", "nlt": f"~({M})({p} < {q})", "nle": f"~({M})({p} <= {q})",
              "ord": f"~{un}"}[m[3:-2]]
        return f"{{Xmm t = {X_(a)}, s = {full(b)}; {X_(a)}.{vb} = {ve};}}"
    if m in ("ucomiss", "comiss", "ucomisd", "comisd"):
        kind, T = ("f", "float") if m.endswith("ss") else ("df", "double")
        return (f"{{{T} p = {X_(a)}.{kind}[0], q = {lane(b, kind)}; pf = isunordered(p, q); "
                f"zf = pf || p == q; cf = pf || p < q; of = sf = 0;}}")
    if m in ("cvtsi2ss", "cvtsi2sd"):
        kind, T = ("f", "float") if m.endswith("ss") else ("df", "double")
        return f"{X_(a)}.{kind}[0] = ({T})(s32){x.read(b)};"
    if m in ("cvttss2si", "cvttsd2si", "cvtss2si", "cvtsd2si"):
        v = lane(b, "f" if "ss" in m else "df")
        if not m.startswith("cvtt"):
            v = f"rint({v})"
        return x.write(a, f"to_i32({v})")
    if m == "cvtss2sd":
        return f"{X_(a)}.df[0] = {lane(b, 'f')};"
    if m == "cvtsd2ss":
        return f"{X_(a)}.f[0] = (float){lane(b, 'df')};"
    if m == "cvtps2pd":
        src = X_(b) + ".q[0]" if isx(b) else f"rd64({x.addr(b)})"
        return f"{{Xmm s = {{{{0}}}}; s.q[0] = {src}; {X_(a)}.df[1] = s.f[1]; {X_(a)}.df[0] = s.f[0];}}"
    if m in ("cvtdq2ps", "cvttps2dq", "cvtps2dq"):
        if m == "cvtdq2ps":
            return f"{{Xmm s = {full(b)}; {X_(a)}.vf = __builtin_convertvector(s.vi, v4f);}}"
        e = {"cvtdq2ps": "r.f[i] = (float)s.i[i]", "cvttps2dq": "r.i[i] = to_i32(s.f[i])",
             "cvtps2dq": "r.i[i] = to_i32(rintf(s.f[i]))"}[m]
        return f"{{Xmm s = {full(b)}, r; for (int i = 0; i < 4; i++) {e}; {X_(a)} = r;}}"
    x.fail()


def table_targets(binary, op, addrs):
    """Where "jmp [table + reg * 4]" can go: the entries of the table which point into the function. The table
    is read as long as its words are addresses in the function's section, so past its end rather than short of
    it: that only adds targets. "?" if the jump is of another kind."""
    m = op.mem if op.type == X.X86_OP_MEM else None
    if m is None or m.scale != 4 or not m.index or m.base or m.segment:
        return "?"
    table = m.disp & 0xffffffff
    where, code = binary.section(table), binary.section(min(addrs))
    targets = []
    while where and code:
        raw = where[1][table - where[0]:table - where[0] + 4]
        t = int.from_bytes(raw, "little")
        if len(raw) != 4 or not code[0] <= t < code[0] + len(code[1]):
            break
        if t in addrs:
            targets.append(t)
        table += 4
    return sorted(set(targets)) if targets else "?"


# ---- the x87 stack with fixed register numbers ----
# x87() writes ST(i), fpush and fpop, which go through c->top at run time: every access computes an index and goes
# through memory. Inside a function top is nearly always known once the first x87 instruction has run, so the
# registers are addressed by their numbers (c->st[5]), which the compiler can keep in host registers.
# Where top is not known (function entry, after calls, where paths with different tops meet) the first x87
# instruction says which top it wants (X87_AT, cpu.h); the registers are turned if it is another one.
ST_RE = re.compile(r"(?<![A-Za-z_])ST\((\d)\)")


def x87_rewrite(code, top):
    """-> (code with fixed registers, top afterwards)"""
    out, i = [], 0
    while i < len(code):
        m = ST_RE.match(code, i)
        if m:
            out.append(f"c->st[{(top + int(m.group(1))) & 7}]")
            i = m.end()
        elif code.startswith("fpush(c, ", i):
            j, depth = i + 9, 1
            while depth:
                depth += {"(": 1, ")": -1}.get(code[j], 0)
                j += 1
            assert code[j] == ";", code
            value, _ = x87_rewrite(code[i + 9:j - 1], top)
            top = (top - 1) & 7
            out.append(f"c->st[{top}] = {value}; c->top = {top};")
            i = j + 1
        elif code.startswith("fpop(c);", i):
            top = (top + 1) & 7
            out.append(f"c->top = {top};")
            i += 8
        else:
            out.append(code[i])
            i += 1
    return "".join(out), top


def x87_fixed(func, body, flow, has_switch):
    UNKNOWN = "?"
    n = len(body)
    index = {a: i for i, (a, _) in enumerate(body)}
    uses, reads, grows = [False] * n, [0] * n, [0] * n
    for i, (a, c) in enumerate(body):
        if not flow[i][3] or not ("fpush(c" in c or "fpop(c" in c or ST_RE.search(c)):
            continue
        uses[i] = True
        assert "if (" not in c or ("fpush(c" not in c and "fpop(c" not in c), c
        # how many registers it needs on the stack, and by how much the stack grows
        reads[i] = max([int(k) + 1 for k in ST_RE.findall(c)] + [c.count("fpop(c")])
        grows[i] = c.count("fpush(c") - c.count("fpop(c")

    def guess(i):
        """The top to ask for where it is not known: 0 means an empty stack, and compiled code has an empty
        stack at every call and return (but for a returned value). So walk on from here to the next call or
        return: what is popped on the way, less what is pushed, was on the stack here (after a call, the value
        it returned). A wrong guess costs time, not correctness."""
        depth, need, seen = 0, 0, set()
        while i not in seen and len(seen) < 200:
            seen.add(i)
            if flow[i][2]:
                break
            if uses[i]:
                need = max(need, reads[i] - depth)
                depth += grows[i]
            falls, jumps = flow[i][0], flow[i][1]
            if falls and i + 1 < n:
                i += 1
            elif isinstance(jumps, int):
                i = index[jumps]
            else:
                break
        return (8 - min(max(need, -depth), 7)) & 7

    wants = {}

    def want(i):
        if i not in wants:
            wants[i] = guess(i)
        return wants[i]

    # a jump through a table whose entries could not be read can go anywhere in the function
    anywhere = any(flow[i][1] == "?" for i in range(n))

    def after(i, state):
        if flow[i][2]:
            return UNKNOWN
        if not uses[i]:
            return state
        return x87_rewrite(body[i][1], want(i) if state == UNKNOWN else state)[1]

    before = [None] * n  # None: not reached yet
    if anywhere:
        before = [UNKNOWN] * n
    else:
        before[index[func.addr]] = UNKNOWN
        todo = [index[func.addr]]
        while todo:
            i = todo.pop()
            state = after(i, before[i])
            falls, jumps = flow[i][0], flow[i][1]
            targets = jumps if isinstance(jumps, list) else [] if jumps is None else [jumps]
            for j in ([i + 1] if falls and i + 1 < n else []) + [index[t] for t in targets]:
                merged = state if before[j] in (None, state) else UNKNOWN
                if merged != before[j]:
                    before[j] = merged
                    todo.append(j)
    out = []
    for i, (a, c) in enumerate(body):
        if uses[i]:
            state = before[i] if before[i] is not None else UNKNOWN
            if state == UNKNOWN:
                c = f"X87_AT({want(i)}); " + x87_rewrite(c, want(i))[0]
            else:
                c = x87_rewrite(c, state)[0]
        out.append((a, c))
    return out


def translate(binary, func, insns):
    addrs = {i.address for i in insns}
    end = func.addr + binary.funcs[func.addr][0]
    labels, body, flow = set(), [], []
    has_switch = any(i.mnemonic.split()[-1] == "jmp" and i.operands[0].type != X.X86_OP_IMM for i in insns)

    for ins in insns:
        x = Ctx(binary, func, ins)
        parts = ins.mnemonic.split()
        x.locked = parts[0] == "lock" and ins.operands[0].type == X.X86_OP_MEM
        if parts[0] in ("lock", "notrack", "bnd"):
            parts = parts[1:]
        m, ops = parts[-1], ins.operands
        nxt = ins.address + ins.size
        # for the x87 pass: does control fall through, a jump target inside the function, is the x87 state
        # unknown afterwards (a call), is it an x87 instruction
        falls, jumps, calls, fpu = True, None, False, False

        def goto(target):
            if target in addrs:
                labels.add(target)
                return f"goto L_{target:08x};"
            if target not in binary.funcs:
                x.fail("jump into the middle of another function")
            func.callees.add(target)
            return f"{{F_{target:08x}(c); return;}}"

        if m == "call":
            if ops[0].type == X.X86_OP_IMM:
                t = ops[0].imm
                if t == nxt:
                    c = f"push32(c, 0x{nxt:x}u);"
                else:
                    if t not in binary.funcs:
                        x.fail("call to unknown target")
                    calls = "get_pc_thunk" not in binary.funcs[t][1]
                    if t in binary.plt and binary.imports[binary.plt[t]] == "_setjmp":
                        func.host_only = True
                        c = f"push32(c, 0x{nxt:x}u); GUEST_SETJMP(c);"
                    elif "get_pc_thunk" in binary.funcs[t][1]:
                        r = {"ax": "a", "bx": "bx", "cx": "c", "dx": "d", "si": "si", "di": "di",
                             "bp": "bp"}[binary.funcs[t][1][-2:]]
                        c = f"wr32(c->sp.e - 4, 0x{nxt:x}u); c->{r}.e = 0x{nxt:x}u;"
                    else:
                        func.callees.add(t)
                        c = f"push32(c, 0x{nxt:x}u); F_{t:08x}(c);"
            else:
                func.indirect = True
                calls = True
                c = f"{{u32 t = {x.read(ops[0])}; push32(c, 0x{nxt:x}u); guest_indirect(c, t);}}"
        elif m == "ret":
            falls = False
            c = f"c->sp.e += {4 + (ops[0].imm if ops else 0)}; return;"
        elif m == "jmp":
            falls = False
            if ops[0].type == X.X86_OP_IMM:
                c = goto(ops[0].imm)
                jumps = ops[0].imm if ops[0].imm in addrs else None
            else:
                c = f"target = {x.read(ops[0])}; goto dispatch;"
                jumps = table_targets(binary, ops[0], addrs)
        elif m[0] == "j" and m[1:] in CC:
            c = f"if ({CC[m[1:]]}) {goto(ops[0].imm)}"
            jumps = ops[0].imm if ops[0].imm in addrs else None
        elif m in ("jecxz", "loop"):
            cond = "!c->c.e" if m == "jecxz" else "--c->c.e"
            c = f"if ({cond}) {goto(ops[0].imm)}"
            jumps = ops[0].imm if ops[0].imm in addrs else None
        elif m == "emms":  # MMX is not translated, so there is no state to reset
            c = ";"
        elif m in ("hlt", "ud2", "int3"):
            falls = False
            c = f"guest_trap(c, 0x{ins.address:x}u);"
        else:
            c = x87(x)
            fpu = c is not None
            if c is None:
                c = string_op(x, parts)
            if c is None:
                c = sse(x, m, ops)
            if c is None:
                c = integer(x, m, ops)
            if c is None:
                x.fail()
        body.append((ins.address, c))
        flow.append((falls, jumps, calls, fpu))

    if has_switch:
        labels |= addrs
    # "fild qword; fistp qword" is an 8 byte copy (the 64 bit atomics). Do it with
    # integers: a double, as used on ARM64, would drop the low bits.
    for i, (a, b) in enumerate(zip(insns, insns[1:])):
        if (a.mnemonic, b.mnemonic) == ("fild", "fistp") and b.address not in labels \
                and a.operands[0].size == b.operands[0].size == 8:
            src, dst = (Ctx(binary, func, n).addr(n.operands[0]) for n in (a, b))
            body[i] = (a.address, f"wr64({dst}, rd64({src}));")
            body[i + 1] = (b.address, ";")
    body = x87_fixed(func, body, flow, has_switch)
    out = [f"/* {binary.funcs[func.addr][1]} */", f"void F_{func.addr:08x}(Cpu *restrict c) {{",
           "  u8 cf = 0, zf = 0, sf = 0, of = 0, pf = 0;",
           "  (void)cf; (void)zf; (void)sf; (void)of; (void)pf;"]
    if has_switch:
        out.append("  u32 target;")
    if insns[0].address != func.addr:  # shared code below the entry
        labels.add(func.addr)
        out.append(f"  goto L_{func.addr:08x};")
    for a, c in body:
        if a in labels:
            out.append(f"L_{a:08x}:;")
        out.append("  " + c)
    out.append(f"  guest_trap(c, 0x{end:x}u);")
    if has_switch:
        out.append("dispatch:\n  switch (target) {")
        out += [f"  case 0x{a:x}u: goto L_{a:08x};" for a in sorted(addrs)]
        out.append("  default: guest_indirect(c, target); return;\n  }")
    out.append("}\n")
    return "\n".join(out)
