#!/usr/bin/env python3
"""Static x86-32 -> C lifter for Buddha.bin.x86 (prototype).

  coverage            try to lift every function, report what is missing
  emit [--select f]   write C for all functions whose direct call tree lifts
                      (testable subset; --all for everything; see lift/test/)

Needs capstone and pyelftools (see tools/container/).
"""
import argparse
import bisect
import collections
import re
import sys
from pathlib import Path

from capstone import x86 as X
from capstone import CS_ARCH_X86, CS_MODE_32, Cs
from elftools.elf.elffile import ELFFile

sys.path.append(str(Path(__file__).resolve().parent))
from translate import Unsupported, translate  # noqa: E402


class Binary:
    def __init__(self, path):
        with open(path, "rb") as f:
            elf = ELFFile(f)
            self.sections = [(s["sh_addr"], s.data()) for s in elf.iter_sections()
                             if s["sh_flags"] & 4 and s.name not in (".init", ".plt", ".fini")]
            self.loaded = [s.data() for s in elf.iter_sections()
                           if s["sh_flags"] & 2 and s["sh_type"] != "SHT_NOBITS"]
            self.labels = set()  # symbols without type: entry points in hand written code
            sized, unsized = {}, {}
            for s in elf.get_section_by_name(".symtab").iter_symbols():
                a, n = s["st_value"], s["st_size"]
                if s["st_info"]["type"] == "STT_NOTYPE" and s.name and self.section(a):
                    self.labels.add(a)
                if s["st_info"]["type"] != "STT_FUNC" or not self.section(a):
                    continue
                if not n:
                    unsized.setdefault(a, s.name)
                elif a not in sized or n > sized[a][0]:
                    sized[a] = (n, s.name)
            # Hand-written assembly (Bink) has no sizes: up to the next symbol.
            self.unsized = set(unsized) - set(sized)
            starts = sorted(sized.keys() | unsized.keys())
            for i, a in enumerate(starts):
                if a not in sized:
                    base, data = self.section(a)
                    end = base + len(data)
                    if i + 1 < len(starts):
                        end = min(end, starts[i + 1])
                    sized[a] = (end - a, unsized[a])
            self.funcs = sized
            self.imports, self.plt = self.read_plt(elf)
        for a, n in self.plt.items():
            self.funcs[a] = (16, "plt:" + self.imports[n])
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        self.discover()
        self.starts = sorted(self.funcs)

    def discover(self):
        """Hand written assembly (Bink) calls local functions that have no symbol:
        every direct call target outside .text becomes a function reaching to the
        next known start."""
        text = max(self.sections, key=lambda s: len(s[1]))
        self.find_callees([a for a in self.funcs if self.section(a) != text and a not in self.plt], text)
        self.find_pointed()

    def find_pointed(self):
        """Functions without symbol that are only reached through a pointer (thread
        entries, codec tables): any word in the image that points at a "push ebp;
        mov ebp, esp" outside all known code."""
        starts = sorted(self.funcs)
        sized = [a for a in starts if a not in self.unsized]
        reached = {i.address for a in self.unsized for i in self.follow(a, strict=False)}
        found = set()
        for data in self.loaded:
            for off in range(len(data) - 3):
                t = int.from_bytes(data[off:off + 4], "little")
                where = self.section(t)
                if not where or t in self.funcs or t in reached:
                    continue
                first = int.from_bytes(where[1][t - where[0]:t - where[0] + 4], "little")
                if self.section(first):  # a table, not code
                    continue
                if t not in self.labels and \
                        where[1][t - where[0]:t - where[0] + 3] not in (b"\x55\x89\xe5", b"\x55\x8b\xec"):
                    continue
                i = bisect.bisect_right(sized, t) - 1
                if i < 0 or t >= sized[i] + self.funcs[sized[i]][0]:
                    found.add(t)
        for t in sorted(found):
            base, data = self.section(t)
            later = [s for s in starts + sorted(found) if t < s < base + len(data)]
            self.funcs[t] = (min(later, default=base + len(data)) - t, f"local_{t:08x}")
            self.unsized.add(t)
        self.find_callees(sorted(found))

    def find_callees(self, todo, skip=None):
        """Add the unknown direct call targets of the given functions; returns them."""
        added = []
        while todo:
            a = todo.pop()
            if a in self.unsized:
                insns = self.follow(a, strict=False)
            else:
                base, data = self.section(a)
                insns = self.md.disasm(data[a - base:a - base + self.funcs[a][0]], a)
            for i in insns:
                if i.mnemonic != "call" or not i.op_str.startswith("0x"):
                    continue
                t = int(i.op_str, 16)
                where = self.section(t)
                if t in self.funcs or t == i.address + i.size or not where or where == skip:
                    continue
                later = [s for s in self.funcs if t < s < where[0] + len(where[1])]
                end = min(later, default=where[0] + len(where[1]))
                name, size = self.local(t, where)
                self.funcs[t] = (min(end - t, size) if size else end - t, name)
                self.unsized.add(t)
                todo.append(t)
                added.append(t)
        return added

    import_base = 0  # added to the import numbers in the generated code

    def local(self, addr, where):
        """(name, size or 0) of a function found as a call target."""
        return f"local_{addr:08x}", 0

    @staticmethod
    def read_plt(elf):
        """-> (import names, {PLT entry address: import number})"""
        rel = elf.get_section_by_name(".rel.plt")
        symbols = elf.get_section(rel["sh_link"])
        got = {r["r_offset"]: symbols.get_symbol(r["r_info_sym"]).name for r in rel.iter_relocations()}
        plt = elf.get_section_by_name(".plt")
        data, names, entries = plt.data(), [], {}
        for off in range(0, len(data), 16):
            slot = int.from_bytes(data[off + 2:off + 6], "little")
            if data[off:off + 2] == b"\xff\x25" and slot in got:
                entries[plt["sh_addr"] + off] = len(names)
                names.append(got[slot])
        return names, entries

    def section(self, addr):
        for base, data in self.sections:
            if base <= addr < base + len(data):
                return base, data
        return None

    def follow(self, addr, strict=True):
        """The instructions reachable from addr, for hand written code with data
        between them and tails shared by several functions. Jump tables are read as
        far as they point to code nearby."""
        base, data = self.section(addr)
        lo, end = max(base, addr - 0x10000), min(base + len(data), addr + 0x10000)
        seen, todo = {}, [addr]
        while todo:
            a = todo.pop()
            while lo <= a < end and a not in seen:
                i = next(self.md.disasm(data[a - base:end - base], a, 1), None)
                if not i:
                    if strict:
                        raise Unsupported(f"undecodable bytes @{a:08x}")
                    break
                seen[a] = i
                m = i.mnemonic.split()[-1]
                if m.startswith(("j", "loop")):
                    op = i.operands[0]
                    if op.type == X.X86_OP_IMM:
                        todo.append(op.imm)
                    elif op.type == X.X86_OP_MEM and op.mem.scale == 4 and op.mem.index:
                        table = op.mem.disp & 0xffffffff
                        where = self.section(table)
                        while where:
                            raw = where[1][table - where[0]:table - where[0] + 4]
                            t = int.from_bytes(raw, "little")
                            if len(raw) != 4 or not lo <= t < end:
                                break
                            todo.append(t)
                            table += 4
                if m in ("jmp", "ret", "hlt", "ud2", "int3"):
                    break
                a += i.size
        return [seen[a] for a in sorted(seen)]

    def disasm(self, addr):
        if addr in self.unsized:
            return self.follow(addr)
        size = self.funcs[addr][0]
        base, data = self.section(addr)
        insns = list(self.md.disasm(data[addr - base:addr - base + size], addr))
        if sum(i.size for i in insns) != size:
            raise Unsupported("undecodable bytes")
        return insns


THUNKS = {0x04: "ax", 0x0c: "cx", 0x14: "dx", 0x1c: "bx", 0x2c: "bp", 0x34: "si", 0x3c: "di"}


class SharedObject(Binary):
    """A position independent i386 shared library (FMOD), loaded at the fixed guest
    address `base`. Functions come from the unwind tables (.eh_frame) and the exports;
    the PLT entries are `jmp *got(%ebx)`. Addresses in the generated code are final."""

    def __init__(self, path, base, import_base):
        self.base, self.import_base = base, import_base
        with open(path, "rb") as f:
            elf = ELFFile(f)
            self.sections = [(s["sh_addr"] + base, s.data()) for s in elf.iter_sections()
                             if s["sh_flags"] & 4 and s.name not in (".init", ".plt", ".fini")]
            self.loaded = []
            self.labels = set()
            self.unsized = set()
            names = {}
            self.exports = {}
            for s in elf.get_section_by_name(".dynsym").iter_symbols():
                if s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT", "STT_NOTYPE") \
                        and s.name:
                    self.exports[s.name] = s["st_value"] + base
                    if s["st_info"]["type"] == "STT_FUNC":
                        names.setdefault(s["st_value"] + base, s.name)
            for n, a in self.exports.items():  # also symbols without type, like FMOD_OS_SupportsSSE
                if self.section(a):
                    names.setdefault(a, n)
            starts = set()
            for e in elf.get_dwarf_info().EH_CFI_entries():
                if hasattr(e, "header") and "initial_location" in e.header:
                    a = e.header["initial_location"] + base
                    if self.section(a) and e.header["address_range"]:
                        starts.add((a, e.header["address_range"]))
            self.funcs = {}
            for a, n in sorted(starts):
                self.funcs.setdefault(a, (n, names.get(a, f"sub_{a:08x}")))
            for a, n in names.items():  # exports without unwind information
                if a not in self.funcs and self.section(a):
                    self.funcs[a] = (0, n)
            self.fix_sizes()
            self.add_pointed(elf, base)
            self.imports, plt = self.read_pic_plt(elf)
            self.plt = {a + base: n for a, n in plt.items()}
            # constructors
            self.init = []
            ia = elf.get_section_by_name(".init_array")
            if ia:
                d = ia.data()
                self.init = [int.from_bytes(d[i:i + 4], "little") + base for i in range(0, len(d), 4)]
                for a in self.init:
                    if a not in self.funcs and self.section(a):
                        self.funcs[a] = (0, f"init_{a:08x}")
                self.fix_sizes()
            self.dynamic_undefined = [s.name for s in elf.get_section_by_name(".dynsym").iter_symbols()
                                      if s["st_shndx"] == "SHN_UNDEF" and s.name]
        for a, n in self.plt.items():
            self.funcs[a] = (16, "plt:" + self.imports[n])
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        self.starts = sorted(self.funcs)

    def add_pointed(self, elf, base):
        """Code only reached through a data pointer (relocated words, vtables) without unwind
        information: a word that points into .text outside every known function."""
        segments = [(p["p_vaddr"], p["p_offset"], p["p_filesz"]) for p in elf.iter_segments() if p["p_type"] == "PT_LOAD"]
        raw = elf.stream

        def word(vaddr):
            for v, o, n in segments:
                if v <= vaddr < v + n - 3:
                    raw.seek(o + vaddr - v)
                    return int.from_bytes(raw.read(4), "little")
        rel = elf.get_section_by_name(".rel.dyn")
        starts = sorted(self.funcs)
        ends = [a + self.funcs[a][0] for a in starts]
        found = set()
        for r in rel.iter_relocations():
            if r["r_info_type"] != 8:  # R_386_RELATIVE
                continue
            t = word(r["r_offset"])
            if t is None:
                continue
            t += base
            if not self.section(t) or t in self.funcs:
                continue
            i = bisect.bisect_right(starts, t) - 1
            if i >= 0 and t < ends[i]:
                continue  # inside a function: a jump table or a label
            found.add(t)
        for t in found:
            self.funcs[t] = (0, f"data_{t:08x}")
        self.fix_sizes()
        self.pointed = sorted(found)

    def fix_sizes(self):
        """Functions without a size reach to the next start."""
        starts = sorted(self.funcs)
        for i, a in enumerate(starts):
            if self.funcs[a][0] == 0:
                base, data = self.section(a)
                end = base + len(data)
                if i + 1 < len(starts):
                    end = min(end, starts[i + 1])
                self.funcs[a] = (end - a, self.funcs[a][1])

    def local(self, addr, where):
        base, data = where
        raw = data[addr - base:addr - base + 4]
        if len(raw) == 4 and raw[0] == 0x8b and raw[2] == 0x24 and raw[3] == 0xc3 and raw[1] in THUNKS:
            return f"get_pc_thunk.{THUNKS[raw[1]]}", 4
        return f"local_{addr:08x}", 0

    @staticmethod
    def read_pic_plt(elf):
        rel = elf.get_section_by_name(".rel.plt")
        symbols = elf.get_section(rel["sh_link"])
        got = {r["r_offset"]: symbols.get_symbol(r["r_info_sym"]).name for r in rel.iter_relocations()}
        gotplt = elf.get_section_by_name(".got.plt")["sh_addr"]
        plt = elf.get_section_by_name(".plt")
        data, names, entries = plt.data(), [], {}
        for off in range(0, len(data), 16):
            e = data[off:off + 16]
            if e[0:2] == b"\xff\xa3":  # jmp *disp(%ebx)
                slot = gotplt + int.from_bytes(e[2:6], "little", signed=True)
            elif e[0:2] == b"\xff\x25":
                slot = int.from_bytes(e[2:6], "little")
            else:
                continue
            if slot in got:
                entries[plt["sh_addr"] + off] = len(names)
                names.append(got[slot])
        return names, entries


# Hand written replacements, by address in this binary.
OVERRIDES = {
    # _CPU_available probes with pushfd/popfd and cpuid: report no extensions, so
    # that Bink takes its plain code paths.
    0x0946ea50: "c->a.e = 0; c->sp.e += 4;",
    # BinkFMODAudio_DF, the game's Bink sound system on FMOD: as the original (FMOD::EventSystem::getSystemObject
    # into 0x9940c1c, return BinkFMOD_Open), but 0 without the FMOD libraries (NOSOUND), so that
    # BinkSetSoundSystem fails and the videos play silent; with the dummy FMOD the Bink sound thread called a
    # null pointer.
    0x08c58c60: "extern int sound_libraries(void); "
                "if (!sound_libraries()) { c->a.e = 0; c->sp.e += 4; return; } "
                "c->sp.e -= 0x1c; wr32(c->sp.e + 4, 0x9940c1cu); wr32(c->sp.e, rd32(0x9938424u)); "
                "push32(c, 0x8c58c78u); F_0863d5b0(c); "
                "c->sp.e += 0x1c; c->a.e = 0x8c589f0u; c->sp.e += 4;",
    # DFMath::HalfToFloat(unsigned short) and FloatToHalf(float): the game's own bit logic, exact (checked against
    # the lifted code for all 65536 halves and 400M random floats). Zero keeps no sign; the denormal path is
    # m * 2^-24, exact in float.
    0x08ab0410: "u32 h = rd32(c->sp.e + 4) & 0xffffu, e = (h >> 10) & 31, m = h & 0x3ffu, s = h >> 15; float f; "
                "if (!e) { if (!m) f = 0.0f; else { f = (float)m * 0x1p-24f; u32 t; __builtin_memcpy(&t, &f, 4); "
                "t |= s << 31; __builtin_memcpy(&f, &t, 4); } } "
                "else { u32 b = (e == 31 && !m) ? (0x7f800000u | s << 31) : (((e + 0x70) << 23) | (m << 13) | (s << 31)); "
                "__builtin_memcpy(&f, &b, 4); } "
                "fpush(c, f); c->sp.e += 4;",
    0x08ab04e0: "u32 x = rd32(c->sp.e + 4), ex = (x >> 23) & 0xff, mant = x & 0x7fffffu, sign = x >> 31, a; "
                "int d = (int)ex - 0x7f; "
                "if (d < -14) { if (d < -25) a = 0; else { a = (mant | 0x800000u) >> (-14 - d); a += (a & 0x1000u) * 2; "
                "if (a & 0x800000u) a = ((ex - 0x6fu) << 10) | sign << 15; else a = (a >> 13) | sign << 15; } } "
                "else if (d == 0x80) a = (sign << 15 | 0x7c00u) | (mant != 0); "
                "else { u32 r = mant + (x & 0x1000u) * 2, lo = 0; "
                "if (r & 0x800000u) { lo = r & 0xfffu; r = 0; d = (int)ex - 0x7e; } a = sign << 15; "
                "if (d > 15) { if (lo > 0x3ff) a |= 0x7fffu; else a |= 0x7c00u | lo; } "
                "else a |= (r >> 13) | ((u32)(d + 15) << 10); } "
                "c->a.e = a; c->sp.e += 4;",
    # libfmodex (loaded at 0x0a000000): FMOD_OS_SupportsSSE says no, so that the mixer takes the x87 paths
    # (the SSE ones use MMX registers, which are not translated)
    0x0a012540: "c->a.e = 0; c->sp.e += 4;",
}


class Function:
    def __init__(self, binary, addr):
        self.addr = addr
        self.callees = set()
        # host_only: depends on things the differential test cannot reproduce
        self.x87 = self.sse = self.indirect = self.host_only = False
        if addr in OVERRIDES:
            self.host_only = True
            self.code = f"/* replaced */\nvoid F_{addr:08x}(Cpu *restrict c) {{ {OVERRIDES[addr]} }}\n"
        elif addr in binary.plt:
            self.host_only = True
            self.code = (f"/* {binary.funcs[addr][1]} */\nvoid F_{addr:08x}(Cpu *restrict c) {{ "
                         f"guest_import(c, {binary.import_base + binary.plt[addr]}); }}\n")
        else:
            self.code = translate(binary, self, binary.disasm(addr))


def lift_all(binary):
    done, failed = {}, {}

    def lift(addrs):
        for addr in addrs:
            try:
                done[addr] = Function(binary, addr)
                failed.pop(addr, None)
            except Unsupported as e:
                failed[addr] = str(e)
    lift(binary.starts)
    while True:  # local functions without symbol, also in .text
        unknown = [a for a, r in failed.items() if r.startswith("call to unknown target")]
        new = binary.find_callees(list(unknown))  # it consumes the list
        if not new:
            break
        binary.starts = sorted(binary.funcs)
        lift(new + unknown)
    return done, failed


class Stub:
    """Stands in for a function that cannot be lifted: traps when called."""
    def __init__(self, addr, reason):
        self.callees = set()
        self.x87 = self.sse = self.indirect = False
        self.host_only = True
        self.reason = reason
        self.code = f"/* not lifted: {reason} */\nvoid F_{addr:08x}(Cpu *restrict c) {{ guest_trap(c, 0x{addr:08x}u); }}\n"


def closure(done):
    """Drop functions that directly call something we cannot lift."""
    good = dict(done)
    while True:
        bad = [a for a, f in good.items() if not f.callees <= good.keys()]
        if not bad:
            return good
        for a in bad:
            del good[a]


def reachable(good, roots):
    seen, todo = set(), list(roots)
    while todo:
        a = todo.pop()
        if a not in seen:
            seen.add(a)
            todo.extend(good[a].callees)
    return seen


def testable(good):
    """Closed call trees without imports, TLS or indirect calls, containing FPU/SSE code."""
    callers = collections.defaultdict(list)
    for a, f in good.items():
        for t in f.callees:
            callers[t].append(a)

    def spread(seed):
        seen, todo = set(seed), list(seed)
        while todo:
            for a in callers[todo.pop()]:
                if a not in seen:
                    seen.add(a)
                    todo.append(a)
        return seen
    bad = spread([a for a, f in good.items() if f.host_only or f.indirect])
    fp = spread([a for a, f in good.items() if f.x87 or f.sse])
    return sorted(fp - bad)


def emit(binary, good, roots, out, per_file, prefix=""):
    out.mkdir(parents=True, exist_ok=True)
    written = set()

    def write(name, text):  # unchanged files keep their time, so make skips them
        path = out / name
        written.add(path)
        if not path.exists() or path.read_text() != text:
            path.write_text(text)
    addrs = sorted(reachable(good, roots))
    write("funcs.h", '#include "cpu.h"\n#include "guest_jmp.h"\n#include "guest_atomic.h"\n' +
          "".join(f"void F_{a:08x}(Cpu *);\n" for a in addrs))
    for n in range(0, len(addrs), per_file):
        write(f"code_{n // per_file:04d}.c",
            '#include "funcs.h"\n\n' +
            "\n".join(good[a].code for a in addrs[n:n + per_file]))
    rootset = set(roots)
    table = "".join(f"  {{0x{a:08x}, F_{a:08x}, {int(a in rootset)}}},\n" for a in addrs)
    imports = "".join(f'  "{n}",\n' for n in binary.imports)
    sfx = f"_{prefix}" if prefix else ""
    write("table.c",
        '#include "funcs.h"\n#include "table.h"\n'
        f"const Entry g_table{sfx}[] = {{\n{table}}};\nconst unsigned g_count{sfx} = {len(addrs)};\n"
        f"const char *const g_imports{sfx}[] = {{\n{imports}  0\n}};\n" +
        
        (f"const ModuleExport g_exports{sfx}[] = {{\n" +
         "".join(f'  {{"{n}", 0x{a:08x}u}},\n' for n, a in sorted(binary.exports.items())) +
         "  {0, 0}\n};\n" f"const unsigned g_init{sfx}[] = {{{', '.join(f'0x{a:08x}u' for a in binary.init)}{', ' if binary.init else ''}0}};\n"
         if prefix else ""))
    write("names.tsv",
        "".join(f"{a:08x}\t{binary.funcs[a][1]}\n" for a in addrs))
    for old in out.glob("*.[cho]"):
        if old not in written:
            old.unlink()
    return len(addrs)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["coverage", "emit"])
    ap.add_argument("binary", type=Path)
    ap.add_argument("-o", "--out", type=Path, default=Path("generated"))
    ap.add_argument("--select", help="regex on mangled names of test roots")
    ap.add_argument("--all", action="store_true", help="emit everything that lifts")
    ap.add_argument("--per-file", type=int, default=100)
    ap.add_argument("--shared", action="store_true", help="a position independent shared library")
    ap.add_argument("--base", type=lambda v: int(v, 0), default=0, help="guest load address of a shared library")
    ap.add_argument("--import-base", type=lambda v: int(v, 0), default=0)
    ap.add_argument("--prefix", default="", help="suffix of the table names of a shared library")
    args = ap.parse_args()

    binary = SharedObject(args.binary, args.base, args.import_base) if args.shared else Binary(args.binary)
    done, failed = lift_all(binary)
    good = closure(done)
    total = sum(s for s, _ in binary.funcs.values())

    def share(addrs):
        n = sum(binary.funcs[a][0] for a in addrs)
        return f"{len(addrs):>6} functions ({100 * len(addrs) / len(binary.funcs):5.1f} %), " \
               f"{100 * n / total:5.1f} % of code bytes"

    print(f"all:                 {share(binary.funcs)}")
    print(f"body lifts:          {share(done)}")
    print(f"+ direct call tree:  {share(good)}")
    reasons = collections.Counter(re.sub(r" @.*", "", r) for r in failed.values())
    print("\ntop blockers (functions):")
    for r, n in reasons.most_common(25):
        print(f"  {n:>6}  {r}")
    if args.command == "emit":
        if args.all:  # keep everything that lifts, stubs only for what does not
            good = {**{a: Stub(a, r) for a, r in failed.items()}, **done}
            missing = {t for f in done.values() for t in f.callees} - good.keys()
            good.update({a: Stub(a, "unknown") for a in missing})
        roots = sorted(good) if args.all else testable(good)
        if args.select:
            roots = [a for a in roots if re.search(args.select, binary.funcs[a][1])]
        n = emit(binary, good, roots, args.out, args.per_file, args.prefix)
        print(f"\n{len(roots)} test roots, {n} functions emitted to {args.out}/")


if __name__ == "__main__":
    main()
