# Analyse (Stand 2026-12-03)

## Binary

`Buddha.bin.x86`: ELF32 i386, **nicht gestrippt** (`.symtab` vorhanden), keine
DWARF-Sektionen (`.debug_info`) gesehen. `.eh_frame` und `.gcc_except_table`
vorhanden, also C++-Exceptions. Bink ist statisch eingebunden (eigene Sektionen).

Erzeugt mit `tools/elfmap.py`:

### Functions: 58340 unique addresses with size info

Grouped by name prefix (heuristic).

| Subsystem | Functions | MB |
|---|---|---|
| other game/engine code | 36632 | 8.55 |
| Game components (Co*) | 9451 | 2.66 |
| Scaleform | 5083 | 1.59 |
| Havok | 5089 | 1.48 |
| Lua | 1666 | 0.45 |
| C++ runtime/boost | 348 | 0.10 |
| Bink | 71 | 0.02 |

### Dynamic imports: 518

| Group | Symbols |
|---|---|
| libc/libm/other | 205 |
| FMOD | 110 |
| SDL2 | 79 |
| pthread/semaphores | 41 |
| OpenGL/GLU/GLX | 40 |
| C++ ABI/exceptions | 18 |
| Steam | 15 |
| zlib | 10 |

### .text instructions: 4057222 (279 distinct mnemonics)

| Kind | Count |
|---|---|
| x87 FPU | 344625 |
| SSE (xmm) | 57363 |
| indirect call | 22953 |
| TLS access (gs:) | 3175 |
| indirect jmp | 2085 |
| rdtsc | 657 |
| cpuid | 3 |

87 mnemonics cover 99 % of all instructions.

## Folgen für den Lifter

- **x87** ist ein großer Anteil. ARM64 hat kein 80-Bit-Format; Rechnen in `double`
  oder `float` muss gegen das Original geprüft werden (Physik, Determinismus).
- **Indirekte Aufrufe** (v. a. wohl vtables) brauchen eine Adress-Dispatch-Tabelle.
- **TLS (`gs:`)**, Threads und Exceptions müssen in der Laufzeit nachgebildet werden.
- **32-Bit-Zeiger**: Gastspeicher als eigener Bereich; alle Bibliotheksaufrufe
  brauchen eine Übersetzungsschicht (Zeiger, Structs, Callbacks).
- **Importe** sind die HLE-Grenze: 518 Symbole. FMOD (110) hat vermutlich keinen
  fertigen Ersatz für Switch-Homebrew; SDL2 und OpenGL gibt es dort.

## Offene Fragen

- Reicht die CPU-Leistung der Switch 1? Noch nichts gemessen.
- Auf der Switch läuft nur Atmosphère, kein L4T. Leistung daher mit einer eigenen `.nro` messen; box86 unter L4T bleibt optional.
- Inneres Format von `.fxo` (offenbar komprimiertes GLSL 1.20).
- Welche GL-Erweiterungen werden zur Laufzeit geladen?

## Nächste Schritte

Siehe [stand.md](stand.md). Offen außerdem: FMOD-Nutzung im Detail kartieren.
