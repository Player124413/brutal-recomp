import re
import subprocess

import gdb

table = [line.rstrip("\n").split("\t") for line in open("../../all/gen/names.tsv")]
plain = subprocess.run(["c++filt"], input="\n".join(n for _, n in table), capture_output=True, text=True,
                       check=True).stdout.splitlines()
names = {a: n for (a, _), n in zip(table, plain)}


class Gbt(gdb.Command):
    """Backtrace with the game's function names (and eax, esp of the guest)."""

    def __init__(self):
        super().__init__("gbt", gdb.COMMAND_STACK)

    def invoke(self, arg, from_tty):
        frame, i = gdb.newest_frame(), 0
        while frame:
            name = frame.name() or "??"
            m = re.fullmatch(r"F_([0-9a-f]{8})", name)
            line = frame.find_sal()
            where = f"  {line.symtab.filename}:{line.line}" if line.symtab else ""
            print(f"#{i:<3} {name}  {names.get(m.group(1), '')[:110] if m else ''}{where if m else ''}")
            frame, i = frame.older(), i + 1


def matching(pattern):
    return [(a, n) for a, n in names.items() if re.search(pattern, n)]


class Gfind(gdb.Command):
    """gfind <regex>: game functions by name."""

    def __init__(self):
        super().__init__("gfind", gdb.COMMAND_DATA)

    def invoke(self, arg, from_tty):
        for a, n in matching(arg)[:60]:
            print(f"F_{a}  {n[:150]}")


class Gbreak(gdb.Command):
    """gbreak <regex>: break on the matching game functions."""

    def __init__(self):
        super().__init__("gbreak", gdb.COMMAND_BREAKPOINTS)

    def invoke(self, arg, from_tty):
        found = matching(arg)
        if len(found) > 20:
            print(f"{len(found)} functions match, narrow it down (gfind)")
            return
        for a, n in found:
            print(n[:150])
            gdb.Breakpoint(f"F_{a}")


Gbt()
Gfind()
Gbreak()
