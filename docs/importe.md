# Importe von `Buddha.bin.x86` und Aufwand (2026-12-05)

514 Funktionsimporte, 23 Datenkopien (`stdin`/`stdout`/`stderr`, C++-Typinfos, leerer
`std::string`), 5 TLS-Relocations, 112 `GLOB_DAT` (bis auf `__gmon_start__` Symbole aus
dem Spiel selbst). Aufrufstellen = direkte `call`/`jmp` auf den PLT-Eintrag, per
Bytesuche gezählt. **Die Aufwände sind grobe Schätzungen, nichts davon ist erprobt.**

| Gruppe | Funktionen | Aufrufstellen | Weg | Aufwand | Risiko |
|---|---|---|---|---|---|
| libc (Strings, Zeit, ctype, Division) | 67 | 6046 | dünne Übersetzer auf newlib | klein | gering |
| Mathe | 37 | 1990 | dünne Übersetzer, Rückgabe über x87-Stack | klein | gering |
| C++-Laufzeit | 18 | 28379 | fast alles Aufräumen/Guards, einige `std::string` | klein bis mittel | gering |
| Speicherverwaltung | 10 | 474 | eigener Allokator im 32-Bit-Gastbereich | mittel | gering |
| Dateien/stdio | 50 | 784 | libnx-Dateisystem; `printf`/`scanf` mit 32-Bit-Varargs, `stat`-Strukturen umbauen | mittel | gering |
| Threads | 43 | 886 | libnx; 32-Bit-Strukturen auf Host-Objekte abbilden | mittel | **hoch** (Speicherordnung ARM64) |
| zlib | 10 | 25 | portlib, `z_stream` umbauen | klein | gering |
| Netzwerk | 18 | 51 | Fehler zurückgeben | klein | gering |
| Steam | 15 | 173 | Attrappe mit Objekten und vtables im Gastspeicher; Erfolge/Speicherstände klären | mittel | mittel |
| Prozess/Lader | 17 | 28 | eigener Lader (`__libc_start_main`, Konstruktoren, `setjmp`) | mittel | mittel |
| SDL2 | 79 | 183 | devkitPro hat SDL2; Zeiger/Strukturen/Callbacks übersetzen | mittel | gering |
| OpenGL direkt | 37 | 99 | Mesa auf der Switch | siehe unten | |
| GLX (`glXGetProcAddressARB`) | 3 | 5670 | Funktionszeiger auf Gast-Stubs abbilden | siehe unten | |
| FMOD (Ex + Event 4.42) | 110 | 255 | siehe unten | **groß** | **hoch** |

## Die großen Brocken

**OpenGL.** Das Binary enthält 2167 weitere `gl*`-Namen (vermutlich ein Lader wie GLEW);
wie viele wirklich benutzt werden, ist offen. Die 13 Shader-Container in `game/OGL/Shaders`
enthalten GLSL `#version 120`; dazu kommt `glProgramStringARB`. Direkt importiert werden
auch Fixed-Function-Aufrufe (`glAlphaFunc`). Zu prüfen: Liefert Mesa auf der Switch ein
Kompatibilitätsprofil, das das alles annimmt? Aufwand: groß (Übersetzer lassen sich zum
Teil generieren).

**FMOD.** Für Switch/ARM64 liegt keine passende Bibliothek in 4.42 vor (nicht gesucht;
im Spiel nur x86). Möglichkeiten: (a) `libfmodex`/`libfmodevent` mit demselben Lifter
übersetzen (ca. 1,4 MB Code; sie haben nur `.dynsym`, interne Funktionen ohne Größe
müssten gefunden werden) und deren Ausgabe auf libnx-Audio legen; (b) die 110 Funktionen
neu implementieren, inklusive FMOD-Event-Dateiformat. (a) erscheint deutlich kleiner.
Für den ersten Start: alle FMOD-Aufrufe als stumme Attrappe.

## Querschnittsthemen

- Gastspeicher auf der Switch: Statt dreier Testpuffer braucht es ein zusammenhängendes
  Fenster (`g_base`); mit libnx virtuellem Speicher zu klären.
- Rückrufe vom Host in den Gast (`qsort`, `pthread_create`, SDL, FMOD).
- TLS: `gs`-Block je Thread, 5 Relocations.
- Exceptions: kein `__cxa_throw`/`__cxa_begin_catch` im Binary, also kein `throw`/`catch`
  im Spielcode. `_Unwind_Resume` darf abbrechen.

## Reihenfolge

1. Lader und Laufzeit unter qemu (ARM64): Relocations, TLS, Konstruktoren, `main`.
   Jeder fehlende Import bricht mit Namen ab; so wird nach Bedarf implementiert.
2. libc, Mathe, Speicher, Dateien, Threads, bis die Spieldaten geladen werden.
3. SDL und OpenGL zunächst als Attrappe, dann echt.
4. Übertragung auf die Switch.
5. FMOD zuletzt.
