# Stand (2026-12-10)

## Vollständiges Telefonjournal: ES3-Auswahl und Pointer-ABI, 2026-12-10

Das exportierte Journal enthält 629869 Zeilen, Shader-Compilerfehler und 13
unaufgelöste GL-Namen. Es wird nicht ins Repository übernommen.
Der Nullaufruf endet weiterhin bei Rückkehradresse `094d70fa`; welche der fehlenden
Funktionen dort aufgerufen wird, ist ohne passenden Gastcode nicht belegt.

Die frühere ES3-Korrektur war unvollständig: `gl/init.c` akzeptiert `LIBGL_ES=3`
nicht direkt, sondern fällt auf `DEFAULT_ES` zurück. CMake und Hosttest bauen jetzt
mit `DEFAULT_ES=3`. Ein neuer Test führt erstmals die komplette Initialisierung
gegen einen ES3-Testtreiber ohne Draw-Buffer-Extensionstring durch und prüft die
**internen** Hardwarewerte sowie den danach konvertierten MRT-Shader. Mit den alten
Flags schlägt er fehl (interne Pufferzahl 1, keine MRT-Direktive), mit den neuen
besteht er (vier Ziele und MRT-Direktive). Eine reine glGetIntegerv-Abfrage hätte
das nicht gefunden: sie kann den Treiberwert statt des Konverterzustands liefern.
Die Testtreiber-Getter überschreiben zudem nicht mehr 16 Elemente bei Skalarabfragen.

Die Glue-Meldungen gingen bisher nur an logcat. Sie werden jetzt zusätzlich nach
stderr und damit ins exportierte Journal geschrieben. Ihr Fehlen war kein Beweis
für eine übersprungene Initialisierung im GL-Thread.

Handgeschriebene Wrapper ergänzen `glGetBufferPointerv` und
`glGetVertexAttribPointerv` (jeweils auch ARB), `glGetNamedBufferPointervEXT`,
`glMapNamedBufferEXT`, `glMapNamedBufferRangeEXT` sowie die zugehörigen EXT-Unmap-
und Flush-Funktionen. Pointer-Ausgaben schreiben exakt vier Byte ins Gastziel;
Buffer-Abfragen liefern die Gastkopie, nicht einen Hostpointer. Named-Maps benutzen
dieselben Schattenkopien wie normale Maps und stellen die Array-Buffer-Bindung wieder her.
`glMultiDrawElementsEXT` benutzt denselben Pfad wie die Core-Variante.
Ein Hosttest prüft Pointer/Offset-Rückübersetzung, eine benachbarte Schutzmarke,
Mapping, Writeback, Unmap und die wiederhergestellte Bindung. Syntaxprüfung,
61 Übersetzer- und 17 Umgebungstests sowie die gl4es-Tests bestehen.

Das sind konkrete Korrekturen, aber kein nachgewiesener erfolgreicher Telefonstart:
insbesondere ist die Zuordnung des Nullaufrufs weiter offen. Die vendorte gl4es-Kopie
bleibt unverändert. Kein Spielcode oder Spielinhalt wird eingecheckt.

## Nullaufruf nach dem Shader-Dump, 2026-12-10

Der neue Telefonausschnitt endet erneut bei Ziel `00000000`, Rückkehradresse
`094d70fa`. Der davor ausgegebene Shader schreibt nur `gl_FragData[0]`;
der Ausschnitt enthält keine Compilerfehlermeldung und beweist keinen Zusammenhang
zwischen Shader und Absturz. Die Ursache des Nullzeigers bleibt offen.

Die echte GL-Brücke protokolliert jetzt fehlende Gast-Funktionsnamen samt
anfragender Gastadresse. Auch abgelehnte `dlopen`-/`dlsym`-Anfragen werden
protokolliert; ein unbekannter indirekter Aufruf gibt zusätzlich die Gastregister aus.
Die Rückgabewerte bleiben unverändert, fehlende Funktionen werden nicht durch
No-op-Stubs ersetzt. Das ist Diagnose, keine Behebung des Absturzes.
Syntaxprüfung einschließlich GL-Brücke sowie 61 Übersetzer- und 17 Umgebungstests
bestehen auf dem Host. Ein erfolgreicher Telefonstart ist weiterhin nicht belegt.
Für die Zuordnung wird das vollständige Journal eines neuen APK mit Spiel benötigt,
nicht nur das Ende des Shader-Dumps.

## Shader-Fehler, zweiter Blick: es sind die vier Ziele, 2026-12-10 (Telefon)

Das Journal vom Telefon zeigt denselben Fehler viele Male, aber jetzt mit einem Muster:
**immer genau drei Fehler je Shader** — `0:111`, `0:115`, `0:125`, dann
`3 compilation errors. No code generated.`, und so weiter für rund sechzig Shader.

Drei ist die Antwort: das Spiel schreibt in vier Ziele (`gl_FragData[0]` bis `[3]`, der
Deferred-Renderer), der Treiber kennt nur eins, also sind `[1]`, `[2]` und `[3]` zu viel — drei
Fehler. Die Zahl in der Meldung (`'1'`) ist die Größe des Arrays, nicht der Index.

Nachgewiesen auf dem Entwicklungsrechner statt geraten: `test/gl4es/shaderconv_check.c` schickt
einen Vier-Ziel-Shader durch `ConvertShader()` mit beiden Profilen. Mit ES 3 und vier Puffern
hängt gl4es `#extension GL_EXT_draw_buffers : enable` an und lässt `gl_FragData[1..3]` stehen;
mit „ES 2“ und einem Puffer hängt es nichts an und schickt die Schreiber trotzdem raus — genau
das, was der Treiber dann ablehnt. Der Test läuft in `check_gl4es.sh` mit.

Dazu eine Zeile im Journal, die beim nächsten Bericht die Frage beantwortet, ohne raten zu
müssen: `gl4es: LIBGL_ES=3, draw buffers 4, colour attachments 4`, und, falls es schiefgeht,
`gl4es: only one draw buffer — a shader that writes gl_FragData[1] will fail …`.

## Shader-Fehler: gl4es wurde die falsche GLES gesagt, 2026-12-10 (Telefon)

Das Journal vom Telefon zeigt `ERROR: 0:120: '[' : array index out of range '1'` und
`N compilation errors. No code generated.` — die Meldung ist vom Adreno-Treiber, der Zeilen im
übersetzten Shader nennt. Ursache gefunden, in gl4es' Quellen nachgelesen:

- Der Kontext ist ES 3.00 (`EGL_CONTEXT_CLIENT_VERSION 3` in `gl/real.c`), gl4es ist aber mit
  `DEFAULT_ES=2` gebaut (`CMakeLists.txt`). Auf ES 3 ist `GL_EXT_draw_buffers` **Kern** und steht
  nicht in `GL_EXTENSIONS`; gl4es zählt es nur über seinen `esversion>2`-Zweig und lässt
  `hardext.maxdrawbuffers` sonst auf 1.
- `shaderconv.c` hängt daran zwei Dinge: die Erlaubnis für `gl_FragData` und das Einfügen von
  `#extension GL_EXT_draw_buffers : enable`. Mit 1 passiert keins von beidem, `gl_FragData[1]` geht
  trotzdem an den Treiber, und Adreno bemisst das Array auf einen Puffer → genau diese Meldung.
- Fix in unserer Klebeschicht (`gl4es_glue.c`, die vendorte Kopie bleibt unangetastet): vor
  `initialize_gl4es()` wird `LIBGL_ES` aus `GL_VERSION` des aktuellen Kontexts gesetzt (3 für ES 3.x,
  2 sonst), wenn nicht schon gesetzt (`gl_env.txt`/Launcher gewinnen). Im Journal:
  `gl4es: LIBGL_ES=3 (the driver says '...')`.
- Geprüft auf dem Entwicklungsrechner: `gl4es_es_level()` (Abbildung von `GL_VERSION`) in
  `test/check_gl4es.sh`, gl4es-Bau und Klebeschicht unverändert grün. **Nicht** geprüft: das Verhalten
  eines echten Adreno-Treibers — dafür braucht es das nächste Journal vom Telefon (mit dem neuen
  Schalter „Подробный журнал шейдеров“, der die übersetzten Shader mitschreibt).

## Launcher: Journal kopieren, Import nachgeschärft, 2026-12-10 (Telefon)

- Das Journal-Fenster hat jetzt **„Копировать“**: die letzten 400 Zeilen gehen in die Zwischenablage (mit
  Bestätigung). Ein Foto vom Dialog verliert die Umbrüche, und genau die braucht man beim Shader-Fehler.
- Neuer Grafik-Schalter **„Подробный журнал шейдеров“** (`LIBGL_DBGSHADERCONV=15`): gl4es schreibt jeden
  übersetzten Shader und das Ergebnis ins Journal. Das ist die Antwort auf „array index out of range“ —
  die Treibermeldung nennt eine Zeile im *übersetzten* Shader, den man ohne den Schalter nie sieht.
- Der Import vergleicht die Namen ohne Rücksicht auf Groß- und Kleinschreibung und sagt bei „kein Spiel“,
  was im gewählten Ordner liegt. „Проверить снова“ gibt es nicht (mehr): geprüft wird beim Zurückkommen und
  nach jedem Import.

## Android, 2026-12-10

Neu: ein Android-Port (arm64-v8a, ab API 26), siehe `docs/android.md`.

Gebaut und auf dem Entwicklungsrechner geprüft (kein NDK hier, also **kein** APK, kein Lauf auf einem Telefon):

- `lift/run/android/`: Plattform (`platform.c`: Gastfenster bei `GUEST_BASE`, Threads auf den schnellen Kernen,
  Log nach `files/log.txt`, Geräteklasse aus Kernen/Takt/Speicher), AAudio, Pad-Zustand (Overlay und echtes
  Pad, echtes Pad hat Vorrang), SDL-Ersatz (`window.c`), JNI (`jni.c`).
- `lift/run/android/gl/`: GLSL-1.20- nach GLSL-ES-3.00-Übersetzer, ARB-Assembler-Übersetzer, Formatpolitik,
  Kompatibilitätsschicht (Matrixstapel, Alpha-Test, Puffer, `glGet*`), EGL-Fenster und -Oberfläche.
- Oberfläche: `ANativeWindow_setBuffersGeometry` auf die Größe, bei der das Spiel zeichnet (`RES`), der
  Compositor skaliert; Seitenverhältnis ist das des Telefons (1600x720 auf 20:9 statt gestauchtem 1280x720).
- App (`app/`): Launcher mit Geräte- und Datenprüfung, Einstellungen (Auflösung, GL-Thread, VSync, Bericht,
  FPS), Sichtprüfung des Spielordners; `TouchControlsView` mit Editor (`files/controls.json`), physische Pads
  als Key-/Motion-Events in SDL-Nummern; `GameActivity` mit SurfaceView, Immersive, Pausenmenü.
- Prüfungen: `sh lift/run/android/build.sh check` → 2765 GL-Wrapper erzeugt, Syntaxprüfung aller Android-
  und Laufzeitdateien grün (`imports_zlib.c` wird ohne Host-`zlib.h` übersprungen), 61 Übersetzertests grün.
  `gl_compat_report()` hängt jetzt im Zehn-Sekunden-Bericht; `NOFLUSH` bleibt aus (Switch: 15 Bilder gekostet);
  `ANDROID=1` wird in `platform_start()` gesetzt, sonst installiert `window.c` die SDL-Ersetzungen nicht.

Nachtrag, gleicher Tag: Desktop-GL läuft jetzt über **gl4es** (`third_party/gl4es`, MIT, 1.1.7, Commit in
`VENDOR.md`), statisch, ohne eigenen Loader und ohne eigenes EGL; die eingebaute Übersetzung
(`gl/glsl120_es300.c`, `gl/arbprog.c`, `gl/compat.c`) bleibt als Rückfallweg und wird mit `GL4ES=0` wieder
nach vorne geschaltet. Geprüft auf dem Entwicklungsrechner: gl4es baut mit den Host-Flags, die
Klebeschicht (`gl4es_glue.c`) wird dagegen übersetzt und gelinkt, und
`lift/run/android/test/check_gl4es.sh` führt sie gegen einen nachgebildeten GLES-Treiber aus — dabei kam
heraus, dass gl4es die ARB-Programm-Einstiegspunkte erst nach der Treibererkennung beantwortet
(`hardext.esversion>1`), also darf `android_gl4es_init()` nicht vor dem ersten Kontext laufen; der Test hält
beides fest. Außerdem: `gl_env.txt` im Spielordner setzt `LIBGL_*`, `GL4ES`, `NOFLUSH`, `RES` und andere
Schalter ohne Neubau.

Nachtrag dazu: der Launcher hat jetzt einen Abschnitt **Grafik** — Übersetzer, Puffer (`LIBGL_FB`),
Texturgröße (`LIBGL_SHRINK`), Nebel je Vertex, Vertex-Puffer, Zustandsfilter, GL-Fehler, glFlush. Der
Launcher schickt sie als `NAME=WERT`-Text über JNI, `platform.c` setzt daraus die Umgebung, und `env.c`
ist der gemeinsame Parser für diesen Text und für `gl_env.txt` (das weiterhin gewinnt). Der Parser hat
einen eigenen Test (`test/env_check.c`, 17 Fälle), weil ein `\r` aus einer Windows-Datei sonst still im
Wert landet.

Und eine Werkstatt dafür: `.github/workflows/android.yml` prüft auf einem Runner erst alles, was kein SDK
braucht, und baut dann mit JDK 17, SDK 34, NDK 27 und CMake 3.22.1 wirklich das APK — inklusive Kontrolle,
dass `libbrutal.so` im APK liegt, EGL/GLES als `NEEDED` hat und gl4es mit drin ist. Das ist inzwischen auch
gelaufen: **grün**, 1,9 MB Artefakt, gut vier Minuten. Damit ist zum ersten Mal ein NDK-Build dieser
Quellen passiert — die Syntaxprüfung auf dem Entwicklungsrechner hatte vorher nie einen echten Compiler für
arm64 gesehen.

Das Spiel kommt jetzt auf Zuruf herein: „Run workflow“ hat ein Feld `game_url` (oder das Secret `GAME_URL`,
weil die Laufseite öffentlich ist), der APK-Job lädt die Datei, prüft, dass sie ein 32-Bit-x86-ELF ist, hebt
sie und baut das erzeugte C mit `-DREQUIRE_GAME=ON` ein. Per Push passiert das nie. Wer den Weg ohne Spiel
ausprobieren will, schreibt `fixture` hinein: dann wird aus drei Instruktionen ein winziges i386-ELF gebaut
und durch dieselbe Kette geschickt — Heber, `REQUIRE_GAME=ON`, NDK-Übersetzung von erzeugtem C.

Die Spieldaten muss man nicht mehr von Hand hinkopieren: der Launcher hat einen Knopf „Импортировать
данные игры“ / „Import game data“ (`GameImport.kt`). Er öffnet die Ordnerauswahl des Systems, sucht darin
(bis drei Ebenen tief) den Spielordner — `Buddha.bin.x86` oder mindestens zwei von `OGL`, `Data`, `Linux` —,
prüft den freien Platz, und kopiert rekursiv nach `files/game`. Vorhandene Dateien gleicher Größe werden
übersprungen, geschrieben wird als `.part` und dann umbenannt, der Knopf wird zur Abbruch-Taste, darunter
läuft der Stand mit. „Проверить снова“ / „Check again“ ist weg — der Launcher prüft beim Zurückkommen und
nach jedem Import selbst. Geprüft auf dem Entwicklungsrechner: `check_kotlin.sh` übersetzt die App samt
`GameImport` gegen die Nachbildungen (dafür sind `Uri`, `ContentResolver`, `Cursor` und `DocumentsContract`
in `app/tools/stubs` dazugekommen); das echte SDK sieht die Datei erst im APK-Job.

Mit dem echten Spiel im Lauf kam der NDK zum ersten Mal an den erzeugten Code — und der ist GCC-Code:
`__builtin_shuffle` (die SSE-Shuffles `pshufd`, `shufps`, `unpck*`) kennt clang nicht, und der NDK ist clang.
`code_0008.c:3058` war die erste Stelle. Behoben in `lift/runtime/cpu.h`: dort steht für clang dieselbe
Bedeutung als Schleife über die Maske (die Maske indiziert die Verkettung beider Vektoren, wie GCC es
definiert), und weil die Maske an jeder Aufrufstelle eine Konstante ist, macht der Optimierer wieder eine
Instruktion daraus — auf arm64 nachgesehen: `zip1`/`zip2`/`ext`. Der Heber schreibt jetzt `x86_shuffle` /
`x86_shuffle_self` statt des Builtins; unter GCC sind das Makros darauf, der Linux- und der Switch-Build
erzeugen also dieselben Instruktionen wie vorher (nachgeprüft: gleiche Bytes). `check_shuffle.sh` rechnet
alle 4355 Masken gegen die Definition und lässt, wenn clang da ist, beide Compiler dasselbe rechnen und
vergleicht die Ausgabe.

Dazu, weil ein Fehler im erzeugten C sonst erst nach vierzig Minuten Gradle auffällt: der APK-Job prüft das
erzeugte C jetzt **vor** Gradle mit dem NDK-clang (`-fsyntax-only`, parallel über alle Dateien) und schreibt
jede verschiedene Fehlermeldung mit Anzahl und einer Fundstelle als Annotation — ein Fehler in tausend
Dateien ist eine Meldung, und ein Lauf mit falschem C endet nach Minuten statt nach einer Stunde. Klein
davor: `test/ndk_probe.c` (die Formen, die der Heber schreibt, für aarch64) — das fängt „der NDK kann das
nicht" in zehn Sekunden.

Der erste Lauf fand drei Sachen, die nur hier grün waren: `check_syntax.sh` holte `EGL/eglext.h` nicht (die
Datei lag zufällig noch im Baum), `check_gl4es.sh` baute gl4es ohne den Pfad zu den `android/`-Ersatzheadern
(weil die Objekte aus einer früheren Sitzung schon da waren), und der Syntaxprüfung fehlte `-DANDROID`, weshalb
`EGLNativeWindowType` als ganze Zahl statt als Zeiger galt — auf gcc 14 ein Fehler. Die Khronos-Header liegen
jetzt in `lift/run/android/test/khronos`, die Prüfung braucht kein Netz mehr, und sie verschärft sich selbst
auf die Diagnosen, die gcc 14 zu Fehlern gemacht hat.
Ohne Spiel im Arbeitsverzeichnis (auf GitHub der Normalfall) schreibt der Workflow eine leere Spieltabelle
und CMake nimmt das nur mit `-DREQUIRE_GAME=OFF` an: das APK installiert und startet, hat aber keinen
Spielcode. Mit dem Spielordner auf einem selbst gehosteten Runner ist es das vollständige APK.

Offen: das APK bauen und auf Geräten messen. Ohne Messung keine Aussage zu 60 fps — die Rechnung aus den
PC-Werten (7,4 ms CPU je Bild) lässt 60 fps nur auf schnellen Geräten erwarten.

## Leistung, 2026-12-06 abends (am PC gemessen, auf der Konsole noch nicht)


Befunde aus dem Konsolen-Log und PC-Läufen:

- Die Zeit je Bild wächst mit den Zeichenaufrufen (ca. 55 µs Spielcode und 24 µs GL je Aufruf auf der Konsole);
  der früher ungeklärte Anstieg in der Mission (45 → 77 ms) ist die Szene (540 → 1090 Aufrufe je Bild), kein Leck.
- Das Spiel macht ca. 29.000 GL-Aufrufe je Bild (27 je Zeichenaufruf), es setzt den Zustand jedes Mal neu.
- Es gibt einen GL-Kontext; Haupt-Thread und `SceneGraph::_RenderThreadMainLoop` reichen ihn sich mit
  `SDL_GL_MakeCurrent` weiter, in der Mission zeichnet und präsentiert nur der Render-Thread (`GLWHO=1` zeigt das).
- Puffer bildet das Spiel 70–80-mal je Bild ab, immer mit „verwerfen“; zurückgelesen wird nie. Ca. 716 KB je Bild
  werden zurückgeschrieben.

Eingebaut und geprüft:

- **Übersetzer:** x87-Register mit festen Nummern (`X87_AT`, Rotation wo `top` unbekannt), Sprungtabellen werden
  gelesen, Spielspeicher über den Typ `GuestMem` und `-fstrict-aliasing` für den erzeugten Code. PC-Benchmark
  9,4 → **7,4 ms** CPU je Bild; 48 Rotationen je Bild im Render-Thread (`x87:`-Zeile bei `STATS`).
  Differentialtest x87: 1824 identisch, 0 abweichend; `double` 75 abweichend wie vorher.
- **GL-Filter** (`gl/cache.c`): ca. 11.400 von 29.000 Aufrufen je Bild entfallen. `GLCACHE=check` prüft jede
  ausgelassene Stelle gegen den Treiber (0 Abweichungen bis in die Mission), `GLCACHE=0` schaltet ab.
- **Zeitmessung je GL-Aufruf nur mit `GLTIME=1`** (vorher immer, zwei Uhrzugriffe je Aufruf). Die Zeile
  `frame … GL calls …` gibt es nur noch damit; ohne steht dort nur die Bildzeit.
- `NOFLUSH=1`: `glFlush` tut nichts. **Auf der Konsole schädlich** (13–17 statt 28–29 FPS, alle Threads im Leerlauf): nicht benutzen.
- **`GLTHREAD=1`** (`gl/thread.c`, Standard aus): ein eigener Thread behält den GL-Kontext und führt die Aufrufe
  aus; die Threads des Spiels reihen sie ein (ca. 18.500 je Bild) und warten nur bei Aufrufen mit Rückgabe
  (ca. 41 je Bild). Puffer-Maps mit „verwerfen“ brauchen den Treiber dabei nicht: das Spiel bekommt die Kopie,
  beim Unmap wird der Inhalt eingereiht. Am PC ohne Fenster und im Fenster (Xvfb, der Pfad der Switch) bis in
  die Mission: Bild korrekt, keine GL-Fehler. Verträgt sich nicht mit `GLCACHE=check`. Auf der Switch läuft
  der GL-Thread auf Kern 1. Der Gewinn ist am PC nicht messbar (llvmpipe), er muss sich auf der Konsole zeigen:
  dort wären es bis zu 13–28 ms GL-Zeit je Bild, die vom Render-Thread wegfallen.
- **Konsole, 2026-12-06 abends (erste Mission, 650–980 Zeichenaufrufe je Bild):** vorher 12–22 FPS (45–85 ms),
  neue `.nro` ohne Schalter 18–26 FPS (38–56 ms, ca. 63 statt 77 µs je Zeichenaufruf), mit `GLTHREAD=1`
  26–30 FPS (34–39 ms), laut Nutzer „bis auf einige Ruckler fast durchgehend 30 FPS“. Auf der Switch ist
  `GLTHREAD` seitdem Standard (`GLTHREAD=0` schaltet ab). Danach eingebaut, auf der Konsole noch ungetestet:
  `glCheckFramebufferStatus` (40-mal je Bild) wartet nicht mehr auf den GL-Thread – Wartestellen 41 → 2 je Bild.
- Ton auf der Konsole: braucht `lib/libfmodex-4.42.16.so` und `lib/libfmodevent-4.42.16.so` neben `Win/` auf
  der SD-Karte (fehlten beim Test: stumm). Noch nie gelaufen. Videos haben nie Ton (`BinkSetSoundSystem`).
- Konsole mit GL-Thread, ohne Ton: 28–29 FPS unabhängig von der Zahl der Zeichenaufrufe, also die 30er-Stufe der
  Bildsynchronisation; `cpu:` zeigt GL-Thread 51–62 %, Render-Thread 38–51 %, Haupt-Thread 32–39 % eines Kerns.
  `RES=640x360` ändert nichts (die Grafikeinheit bremst nicht).
- **Ton läuft auf der Konsole** (2026-12-06 spät): 25–30 FPS in der Mission mit Ton, FMOD-Mischer 10–22 % eines
  Kerns. Die frühere Stille lag an einem unvollständig kopierten `Win`-Ordner (185 Dateien, 4,1 GB; per Hekate
  als USB-Laufwerk kopieren, MTP brach ab). Offen: Spitzenpegel in der Mission am Anschlag (Übersteuerung?),
  Aussetzer bei neuen Effekten (vermutlich Shader-Übersetzung), über 900 Zeichenaufrufe je Bild nur 25 FPS.
- Beim Beenden stellt das Programm die Takte zurück (vorher blieben CPU/GPU/Speicher angehoben; der Nutzer hatte
  nach Spielläufen zweimal USB-Probleme, ein Zusammenhang ist nicht belegt).
- `GLWHO=1` meldet, welche Threads GL aufrufen, den Kontext wechseln und präsentieren.
- Mutex-Objekte des Spiels werden ohne die globale Tabellensperre gefunden (am PC kein messbarer Gewinn).
- Die `.nro` baut (60 MB statt 71 MB). **Auf der Konsole ist nichts davon gelaufen.**

Für den nächsten Konsolentest: einmal ohne alles (Bildzeit vergleichen mit vorher 45–85 ms in der Mission),
dann mit `GLTHREAD=1` (siehe unten), dann `NOFLUSH=1`.

## Hier geht es weiter (Stand 2026-12-06, 22:45)

Konsole: erste Mission mit Ton bei 25–30 FPS, GL-Thread Standard. `build/nx/brutal.nro` von 22:44 misst mit
`GLTIME=1` in `env.txt`, wofür der GL-Thread seine Zeit braucht (Zeilen `gl thread: … ms per frame` und
`gl time:`). **Nächster Schritt: dieser Lauf auf der Konsole** (eine Minute Mission, mit Blitzeffekten), dann
nach den Zahlen entscheiden: Zeichenaufrufe, Zustandsetzen davor oder Bildwechsel. Offene Fragen an den Nutzer:
klingt der Ton verzerrt (Spitzenpegel am Anschlag)? Ruckelt derselbe Effekt auch beim zweiten Mal?
(Geklärt: bei `RES=640x360` füllt das Bild den ganzen Bildschirm, die Konsole streckt es.)

Öffentliches Repository: `public/` (eigenes Git-Repository, github.com/dtnprt/brutal-recomp, MIT), gefüllt
nur durch `tools/publish.sh`; Stand dort: der erste Commit vom 2026-12-06, ohne die Änderungen danach.

## Leistung und Ton, 2026-12-08 (am PC, Konsole ungetestet)

- Gepacktes SSE wird als Vektor übersetzt (`Xmm.vf/vd/vq`, `x86_shuffle` — unter GCC `__builtin_shuffle`,
  unter clang eine Schleife in `cpu.h` —, `VNAN`; im
  Differenztest mit `STRICT_NAN` weiter Lane für Lane): `ParticleVertex::Fill` 5,8 % → 1,5 %,
  `_UpdateParticles` 3,0 % → 1,5 % im Profil; Zeit je Bild am PC gleich (7,2–7,7 ms) bei ca. 12 % mehr
  Zeichenaufrufen in der Messszene (der Ablauf ist nicht ganz gleich). Differenztest x87: 1822 gleich, 1 einmalige
  Schwankung (`08bd25a0`, reines x87, einzeln 4× gleich); ARM64/qemu gegen x86: 0 Abweichungen, 72 Läufe nur NaN-Bits.
- Videos mit Ton, `NOSOUND` ohne Absturz, `GAMELANG=de` (siehe Offene Liste 5 und 6).
- Profil am PC jetzt: `__syscall_cancel_arch_end` (Warten/Futex) 6 %, `OccluderFrustum::TestOcclusion` 4–6 %,
  `x87_rotate` 1,5–3,7 %, `guest_indirect` 3 %, Half-Float-Umrechnung zusammen ca. 4 %.
- Half-Float (5034e19): `HalfToFloat`/`FloatToHalf` als eigener C-Code in `OVERRIDES`, die Bitlogik des Spiels genau
  nachgebildet (Null verliert das Vorzeichen, Denormal `m*2^-24`); geprüft gegen den gelifteten Code: alle 65536
  Halbwerte, 400 Mio. Zufallsfloats, 0 Abweichungen. Profil 4 % → ca. 2,5 %, Zeit je Bild 7,0 ms.
- `OccluderFrustum::TestOcclusion` (Box3-Variante `08aa8770`, 6,8 %): der erzeugte Code ist schon dicht (x87-Werte in
  Registern, 18 Zugriffe auf den Zustand in 2300 Zeilen Assembler); mehr nur per Handersatz der Funktion.

## Offene Liste

1. Konsolentest der Punkte oben; danach `CORES` und GL-Thread-Kern festlegen.
2. Übersetzer weiter: Aufrufe über die Thread-Synchronisation (`__syscall`/`sem_post` ca. 8 % am PC, jede
   Mutex-Operation nimmt zusätzlich `table_lock`), `guest_indirect` (2 %), `-O2` neu messen.
3. Eine schwere Szene (offene Welt, Schlacht) am PC messen: Zeichenaufrufe je Bild.
4. Ton auf der Konsole (FMOD läuft am PC).
5. Deutsch: erledigt am PC (2026-12-08). `GAMELANG=de` (auch `env.txt`) gibt einem neuen Profil die Sprache
   (Text `Loc_deDE`, Sprachausgabe `German_Streaming.fsb`, Menü „Neues Spiel“); ein bestehendes Profil behält
   seine Sprache, umstellen im Optionsmenü. Das Spiel liest sonst `language="deDE"` aus `Data/Config/Buddha.cfg`.
   Nötig sind die Menüvideos `Data/UI/FrontEnd/Movies/DE/` (71 MB, fehlten im entpackten Ordner, ohne sie bleibt
   das Menü schwarz); auf die SD-Karte kopieren. In der Mission und auf der Konsole ungetestet.
6. Videos haben Ton (2026-12-08, am PC: Platzhalter für `BinkSetSoundSystem` im Lifter entfernt, Bink spielt über
   `BinkFMOD_*` in FMOD; Aufnahme mit `AUDIO=` plausibel, etwas Übersteuerung). Auf der Konsole ungetestet.
6. Fehlende Importe: erledigt (2026-12-09, `imports_extra.c`, 513 von 514, `_setjmp` löst der Übersetzer; `LISTMISSING=1` listet sie). Offen: 26 nicht übersetzte MMX-Funktionen (Bink).
7. **Multiplayer (Wunsch des Nutzers, 2026-12-06):** Steam-Ersatz mit eigenem Server steht (2026-12-09, siehe
   `docs/multiplayer.md`): `STEAMSERVER=host:port`, `tools/steamserver.py`. Am PC mit zwei Instanzen: Custom Match,
   Einladen, Beitritt, Partie startet auf beiden. Auf der Konsole ungetestet; Gleichlauf über längere Zeit offen.

## Switch: erster Lauf auf der Konsole, Messungen (Handheld)

Das Spiel läuft bis in die Mission und ist steuerbar (Intro, Menü, Laden, Kampf); kein
Ton (Attrappe). Takt wird angehoben (CPU 1785, GPU 768, Speicher 1600 MHz, vom System
angenommen). Gemessen (`log.txt` auf der Karte, `STATS` ist an): Menü 26–40 FPS,
**Mission 12–22 FPS**, 500–900 Zeichenaufrufe je Bild; je Bild ca. 55 ms: GL-Aufrufe
(Mesa/nouveau) 16–19 ms, Bildwechsel 0,2 ms (V-Sync bremst nicht), „Spiel“ 37–39 ms.
Heap steigt von 130 MB auf ca. 300 MB, genug Speicher. Die Zeit je Bild steigt in der
Mission mit der Zeit (45 → 77 ms), Ursache unbekannt (mehr Last oder Treiber/Objekte).
In der Mission wartet der Render-Thread laut Wartemessung kaum (nur im Menü ein
`nanosleep` des Spiels von 3–5 ms, ein Bildbegrenzer).

Eingebaut: FPS-Anzeige oben links (`FPS=0` blendet aus), `STATS` auch im Fenstermodus
(`frame_stats`), Aufteilung GL/Bildwechsel/Rest, Wartemessung des Render-Threads mit
aufrufender Spielfunktion (`wait:`-Zeilen), Log wird mit `fsync` geschrieben,
Tasten nach Position (`SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0`, A/B und X/Y waren
vertauscht; vom Nutzer noch nicht bestätigt), Profiler auf der Konsole (`PROFILE=s`
in `env.txt`, `profile.bin`; Auswertung `lift/run/profile.py ... <log.txt>`).

**Vorsicht Profiler:** Er hält den Thread an und liest den Befehlszähler; auf der Switch
bleibt ein laufender Thread bevorzugt an Systemaufrufen stehen, das Profil zeigte
deshalb 58 % `svcSleepThread` und ist verzerrt. Nicht als Rechenzeit lesen.

Thread-Verteilung: `CORES=0` (Standard, wie am Anfang: erster Arbeits-Thread teilt
Kern 0 mit dem Render-Thread), `1` (Render-Thread allein auf Kern 0, Arbeiter auf 1
und 2), `2` (keine festen Kerne). Ein einzelner Lauf mit `1` war nicht eindeutig
besser oder schlechter (Szenen waren verschieden). **Offen: Vergleich an derselben
Stelle** (Mission, 60 s stehen, je Einstellung ein Lauf, `frame … ms` vergleichen).

Nächste Schritte (nach Messung): Kernverteilung entscheiden; GL-Last senken (viele
kleine Zeichenaufrufe, Treiberkosten ca. 20 µs je Aufruf); Anstieg der Zeit je Bild
untersuchen; ARM-Kosten der Laufzeit-Basis `g_base` und `-O2` messen; Übersetzer
verbessern; danach Ton (FMOD). Hinweis: Rechenzeitmessung auf der Switch gibt es nicht
(`CLOCK_PROCESS_CPUTIME_ID` fehlt, „0.0 ms CPU“ im Log).

## Switch-Port (`lift/run/switch/`, Anleitung in der README dort)

`build/nx/brutal.nro` (ca. 74 MB) übersetzt und linkt mit devkitPro; **auf der Konsole
noch nie gelaufen.** Aufbau: Plattformschicht (`posix.c` bzw. `switch/platform.c`):
4-GB-Fenster per `virtmemFindAslr`, Seiten aus dem Heap mit `svcMapProcessCodeMemory`
eingeblendet; Fenster, OpenGL (Mesa/nouveau, Compatibility-Profil), Controller über
SDL2 (`linux/window.c`); Log, Ausnahmen mit Aufrufstapel; Threads auf 3 Kerne verteilt.
Speicherbedarf des Spiels bis in die Mission: Heap ca. 380 MB (höchster Messwert),
`mmap` ca. 5 MB. Verschobener Spielspeicher auf x86-64 ohne messbare Kosten (feste
Basis `GUEST_BASE`); die Switch nutzt eine zur Laufzeit gesetzte Basis (Kosten nicht
gemessen; unter qemu testbar mit `WINDOW_AT=0x2000000000`).

Offene Risiken beim ersten Start: Speicher-Einblendung, Mesa-Version und Profil,
Shader, Threadverhalten, Speicherordnung auf ARM, Belegung der Joy-Cons.

## Leistung: erste Messungen (x86-64, Grafikattrappe, Mission)

`lift/run/linux/bench.sh [linux|linux-o2]` (festes Tastenskript, Profiler ab Sekunde
220; eigener Stichprobenprofiler `PROFILE=s`, da `perf` gesperrt ist). Ca. 930
Zeichenaufrufe je Bild: `-O1` 11,2–11,6 ms Prozessorzeit je Bild, `-O2` 11,0–11,7 ms
(kein messbarer Gewinn; auf ARM ungeprüft). Indirekte Aufrufe per Hashtabelle: Anteil
von ca. 3 % auf ca. 2 %. Teuer sind Verdeckungs- und Schnittests
(`OccluderFrustum::TestOcclusion`, `DFMath::TestIntersection`), Partikel,
`MeshSubset::ProcessBlend`, Half-Float-Umrechnung. In diesen Messungen sind noch ca.
5 % Aufwand des simulierten Gamepads enthalten (inzwischen behoben). Größere
Gewinne brauchen Arbeit am Übersetzer oder ersetzte Funktionen.

## Linux-Build zum Debuggen (x86-64, `lift/run/linux/`)

Dieselbe Laufzeit nativ, mit `-g1`, rechnet wie die Switch-Variante mit `double`.
Bau (ca. 10 min): `tools/dev make -s -f lift/run/Makefile ARCH=linux -j4` (vorher
`emit --all`, siehe unten). Start:

    lift/run/linux/run.sh              # Fenster, auf dem Host (braucht Desktop-Sitzung)
    lift/run/linux/run.sh test 300     # ohne Bildschirm im Container, Log build/linux/log.txt
    lift/run/linux/run.sh gdb          # unter gdb; Befehle gbt, gfind, gbreak (Funktionsnamen)

Geprüft: Läufe bis in die Mission mit Kampfszene, ohne GL-Fehler; Fenstermodus auf
virtuellem X-Server mit echten Tastendrücken (Titel, „Continue“, Ladebildschirm; der
Spielstand eines früheren Laufs wird geladen); Start des Programms direkt auf dem Host
ohne Fenster; gdb-Haltepunkt mit Aufrufstapel. **Nicht geprüft:** Fenster auf einem
echten Desktop, Gamepad, Grafikkarte.

Tempo mit `llvmpipe` (Software): Mission ohne Zeichnen 30 Bilder/s (Begrenzung des
Spiels), erstes 3D-Bild ca. 20 s, weitere ca. 0,3 s. Die Intel-GPU ist nicht nutzbar,
solange der Benutzer nicht in der Gruppe `render` ist
(`sudo usermod -aG render $USER`, neu anmelden) oder an der Desktop-Sitzung sitzt.

Nächste Schritte laut Auftrag: Switch-Port, dann Leistung.

## Laufzeit unter qemu: die erste Mission läuft

Ohne Zwischensequenzen (`NOMOVIES=1`) erreicht das Spiel die erste Mission und läuft
dort stabil: ca. 365 Zeichenaufrufe je Bild, ca. 40 Bilder/s unter qemu (ohne echte
Grafik; sagt nichts über die Switch). Zu sehen ist davon nichts, ob das Bild stimmt
oder das Spiel an einem Hinweis wartet, ist offen. Bis dorthin (440 s Lauf):

    NOMOVIES=1 STATS=1 PRESS=60:6,80:0,100:6,120:0,140:6,160:0,185:0,205:0,225:0,245:0,265:0,285:0,330:0,380:0 lift/run/run.sh 440

Mit Videos ist der Ablauf bis `INTR3_Gore` geprüft; die Mission wurde mit Videos nur
bis zu einem inzwischen behobenen Absturz erreicht.

Einschätzung C++-Port statt Rekompilierung (2026-12-05, Schätzung): Spiel und Engine
ca. 46.500 Funktionen / 11,3 MB x86-Code, dazu Scaleform 1,6 MB und Havok 1,5 MB;
von Hand grob 5 bis 15 Personenjahre. Empfehlung: rekompilieren und nur langsame oder
fehlerhafte Funktionen von Hand ersetzen.

## Echte Grafik (`GL=1`)

`lift/run/gl/` bindet die OpenGL-Aufrufe des Spiels an ARM64-Mesa (`llvmpipe`) über
EGL ohne Bildschirm: Hüllen aus den GL-Headern erzeugt (`gen_gl.py`, 2920 Funktionen),
Kontexte, Zeichenketten, Shader-Quellen, abgebildete Puffer, Sync-Objekte von Hand
(`real.c`). Desktop-OpenGL 4.5 Kompatibilitätsprofil; Logos, Menüs und Dialoge werden
sichtbar korrekt gezeichnet, ohne gemeldete GL-Fehler (`GLERR=1`).

    GL=1 SHOT=100 PRESS=... lift/run/run.sh 1500   # Bilder in build/run/root/dump/*.ppm

**Die erste Mission ist in 3D zu sehen** (Tempelszene mit Eddie und den Kuttenträgern,
Beleuchtung, Kerzen, Lichtstrahlen). Ablauf:

    GL=1 NOMOVIES=1 SHOT=100 PRESS=60:6,80:0,100:6,120:0,140:6,160:0,185:0,205:0,230/25:0 lift/run/run.sh 1500

(`230/25:0`: ab Sekunde 230 alle 25 s.) Offen: einzelne schwarze Punkte links im Bild
(Fehler oder Absicht, ungeprüft); in 20 Minuten kein Absturz, aber kaum Spielzeit,
weil jedes gezeichnete Bild ca. 17 s braucht. Die Spielstand-Fehlermeldung kam von
nicht gesetztem `errno` und ist behoben.

Gezeichnet werden nur drei Bilder vor jeder Aufnahme (`DRAW=1`: alle). In der Mission
dauerte das erste gezeichnete Bild 439 s (Shader-Übersetzung unter Emulation), weitere
ca. 12 s; Mesas Shader-Cache liegt in `build/run/mesa-cache`.

## Ablauf bis zur Mission

Das ganze übersetzte Spiel läuft als ARM64-Programm unter qemu (`lift/run/`). Nach
dem Start durchläuft es Konstruktoren, Konfiguration, Renderer-, Sound-, Video- und
Netzwerk-Initialisierung spielt die Logos, den
Realfilm-Prolog und die Menüvideos. Mit dem simulierten Gamepad gelangt es über
„New Game“ durch die Intros `INTR1`, `INTR2` und `INTR3_Gore` (dazwischen wartet je
ein Dialog auf A); ohne Absturz. Zeitplan, mit dem das gelingt:
`PRESS=60:6,80:0,100:6,120:0,140:6,160:0,370:0,385:0,520:0,540:0`. Die dekodierten
Videobilder (nur Helligkeitsebene, 1280×720) wurden gespeichert und angesehen und
sehen korrekt aus. Von der 3D-Grafik des Spiels ist noch nichts geprüft.

Start: `lift/run/run.sh [Sekunden]`, Log in `build/run/log.txt`. Umgebung: `TRACE=1`
(Importe), `FILES=1` (Dateizugriffe), `STATS=1` (Bilder, Zeichenaufrufe), `DUMP=1`
(alle paar Sekunden eine
große Textur nach `build/run/root/dump/`, Verzeichnis vorher anlegen), `PRESS=60:6,80:0`
(Gamepad: Sekunde:SDL-Knopf; 6 Start, 0 A), `TRACE_AT=s` (20.000 Aufrufe ab Sekunde s). Vorher:
`tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen`.
Nach der Zeitgrenze gibt jeder Thread seine Aufrufkette aus (Beendigung ist dann normal).

Attrappen (nichts ist zu sehen oder zu hören):
- OpenGL (ohne `GL=1`) und SDL-Video: alles gelingt, nichts wird gezeichnet. Eingabe nur über `PRESS`.
- FMOD: 110 stumme Funktionen (`gen_fmod.py`).
- Steam: leere Schnittstellen, nur `GetSteamID` liefert eine feste Kennung.
- Netzwerk: schlägt fehl.
- 477 von 514 Importen sind vorhanden; die übrigen brechen beim ersten Aufruf ab.

Eingriffe in den Spielcode (`OVERRIDES` in `lift/lifter.py`):
- `_CPU_available` meldet keine Erweiterungen (Bink nimmt die Wege ohne MMX).
- `BinkSetSoundSystem` meldete Fehlschlag (Platzhalter, 2026-12-08 entfernt): Videos waren ohne Ton.

Nicht übersetzt: 26 Funktionen, fast alle MMX (Bink), eine mit unbekanntem Aufrufziel.
Sie brechen beim Aufruf ab.

Daten: aus dem Installer zusätzlich entpackt: `DFCONFIG` (im Repo),
`Data/UI/FrontEnd/Movies` (227 MB) und `Data/Cutscenes` (2,1 GB), beide nicht im
Repo. `Win/Audio` fehlt.

Differentialtest nach diesen Änderungen am Übersetzer neu gelaufen: x87 gegen
Original 1825 Funktionen identisch, 0 abweichend (20.038 Läufe), 527 nie
durchgelaufen. `double`: 1749 identisch, 76 abweichend; davon ist `08abd990` in zwei
Einzelläufen identisch (Zufallszeiger). Der ARM64-Vergleich und die `.nro` sind
nicht neu gelaufen. Die Zahlen im Abschnitt „Testergebnisse“ sind die älteren.

## Fertig und geprüft

- `tools/extract_installer.py`, `tools/dfpf.py`, `tools/elfmap.py` (siehe Stand 2026-12-03).
- Switch-Toolchain: `tools/switch` (devkitA64 gcc 15.2, libnx).
- Toolchain im Container (`tools/container/Containerfile`, Aufruf über `tools/dev`):
  gcc `-m32`, aarch64-gcc, qemu-user, capstone, pyelftools.
- Lifter, Abdeckung: 99,96 % von 59.141 Funktionen. Importe laufen über `guest_import`.
- Differentialtest `lift/test/` (x87-Variante): 2320 Wurzeln, 2509 Funktionen.

## Testergebnisse (2026-12-05)

Spalten der TSV-Dateien: Adresse, Urteil, gleich, ungleich, Original abgebrochen,
max. rel. Fehler, erste Abweichung.

### x87 gegen Original (`out/analysis/difftest-x87.tsv`)

Zwei Läufe, beide ohne Abweichung (1807 bzw. 1805 Funktionen identisch, 513 bzw. 515
mit Original nie durchgelaufen, ca. 19.700 identische Läufe). Zwischen den Läufen
schwankt nur noch bei einigen Funktionen, ob das Original durchläuft.
"Identisch" gilt nur für diese Zufallseingaben und für die getestete Teilmenge
(keine Importe, kein TLS, keine indirekten Aufrufe).

### `double` gegen Original (`out/analysis/difftest-double.tsv`)

75 Funktionen weichen ab, 1730 identisch (696 von 19.700 Läufen verschieden).
Erwartbar, weil x87 mit 80 Bit rechnet. Zuletzt genau eingeordnet bei 78 Abweichungen
(vor den Korrekturen am Testaufbau): 61 nur im x87-Rückgabewert, davon 55 mit höchstens
ca. 1e-15 relativ, größte 2,75 % (`08abb2c0`); 17 in Speicher/Registern (NaN-Bits,
`-0.0`, letzte Bits, vereinzelt mehr, z. B. `08aae630`, `094ccae0`).
Ob davon etwas im Spiel sichtbar wäre, ist offen.

### ARM64 (qemu) gegen x86, beide `double` (`lift/test/hash.mk`)

19.583 Läufe bitgleich, 70 nur in NaN-Bits verschieden (16 Funktionen), 0 sonstige
Abweichungen. 54 Läufe nur auf einer Seite durchgelaufen: bei früherer Prüfung meist
Zufallszeiger in den Speicher des x86-Testprozesses, dazu Zeitüberschreitungen unter
qemu bei `08776ef0`.

## Alles übersetzt (ARM64)

`emit --all`: 58.838 Funktionen, 249 MB C, 590 Dateien. `lift/all.mk` kompiliert alle
mit `aarch64-linux-gnu-gcc -O1` ohne Fehler: 9,5 min mit `-j3`, 64,8 MB Code.
Offene Symbole: `g_base`, `guest_*`, atomare Helfer, wenige `libm`-Funktionen.
Nicht gelinkt zu einem lauffähigen Programm (Importe fehlen). Stand vor der
`fild`/`fistp`-Korrektur.

## Test-`.nro` für Atmosphère

`build/switch/brutal-difftest.nro` (38 MB, enthält die Spiel-Binärdatei: nur für die
eigene Konsole, nicht weitergeben). Bauen: siehe Kopf von `lift/switch/Makefile`;
`tools/switch` nutzt das Image `docker.io/devkitpro/devkita64` ohne Netzwerk.
Sie führt die auf x86 durchgelaufenen Fälle aus und vergleicht die Prüfsummen.
Probelauf desselben Programms unter qemu (`-O2`): 19.581 identisch, 71 nur NaN-Bits,
0 abweichend, 45 abgebrochen wegen Speicherzugriff außerhalb der drei Puffer.
### Auf der Konsole (2026-12-05, `out/analysis/switch-difftest.txt`)

19.581 identisch, 71 nur NaN-Bits, 0 abweichend, 45 Speicher-Abbrüche. Dieselben
45 Fälle wie unter qemu. Zeit im übersetzten Code 5,3 s, gesamt 84,3 s.
Der Bildschirm wurde während des Laufs einmal schwarz; nach Home-Menü und zurück
zählte der Test weiter. Ursache nicht bestätigt (Vermutung: Abdunkeln). Die neuere
Version schaltet das Abdunkeln ab, schreibt den Fortschritt mit
(`sdmc:/brutal-difftest2.txt`) und ist auf der Konsole nicht ausgeführt.

## Behoben am 2026-12-05

- Signalisierendes NaN: `ldf32`/`ldf64` in `cpu.h`.
- NaN-Vorzeichen: gcc vertauschte Operanden von Addition/Multiplikation (`NANFIRST`,
  nur mit `-DSTRICT_NAN`, im Test-Makefile gesetzt).
- 64-Bit-Atomics (`rrAtomic*64`) verloren auf ARM64 Bits: `fild qword; fistp qword`
  wird jetzt als Ganzzahlkopie übersetzt. Nicht abgedeckt: 64-Bit-Kopien über das
  FPU-Register mit Befehlen dazwischen (850 `fild qword` im Binary, nicht geprüft).
- Testaufbau: Zufallszeiger überschrieben die Sicherungskopie des Ausgangszustands.
  Sie ist jetzt schreibgeschützt. Das erklärt die sporadischen Abweichungen
  (`08696990`, `0946f550`).

## Bekannte Schwächen

- Zwischen zwei Läufen schwankt bei einigen Funktionen, ob das Original durchläuft
  (Zufallszeiger in den Testprozess, ASLR).
- Das Testprogramm muss bei `0x70000000` liegen. Bei `0x40000000` (= 2.0f) trafen als
  Zeiger gelesene Zufalls-Floats den Testaufbau: bis zu 47 Scheinabweichungen, ein Hänger.
- Speicherordnung: normale Zugriffe werden ohne Barrieren übersetzt. x86 (TSO) ist
  strenger als ARM64; mit mehreren Threads auf der Switch ein Risiko.
- `lock`-Befehle sind jetzt atomar übersetzt, aber vom Differentialtest nicht auf
  Nebenläufigkeit geprüft.
- C++-Exceptions: im Spielcode nicht verwendet (siehe `docs/importe.md`).

## Weiter geht es so

1. ARM64-Vergleich (`lift/test/hash.mk`) neu laufen lassen.
2. Mission mit dem Original vergleichen (Bildfehler), Steuerung im Spiel, Videos mit GL.
3. Echte Grafik (OpenGL), echte Eingabe; Portierung auf die Switch (Gast-Speicher
   mit `g_base`).
4. FMOD, MMX-Funktionen, Speicherordnung auf ARM64 bei mehreren Threads.

Einzelne Funktion testen:
`tools/dev env ONLY=<hexadresse> VERBOSE=1 build/difftest-x87/difftest game/Buddha.bin.x86 build/one.tsv`

## Ton (FMOD) und Rechenzeit, 2026-12-06 (Nachmittag)

- Ton: die echten `libfmodex`/`libfmodevent` (i386) werden vom Lifter als Module übersetzt (`lifter.py emit --shared`,
  Basen 0x0a000000 / 0x0a200000), `modules.c` lädt sie, `imports_audio.c` ersetzt libasound (WAV mit `AUDIO=datei`, SDL-Gerät
  oder stumm im Echtzeittakt). Klangdaten: `game/Win/Audio` (4 GB, aus dem Installer, nicht im Repository).
  PC und ARM/qemu laufen bis in die Mission und erzeugen plausiblen Ton. **Auf der Switch ungetestet**
  (SDL-Audio, Rechenzeit des FMOD-Mischers unbekannt). `NOSOUND=1` lädt FMOD nicht. `FMODLOG=1` zeigt FMOD-Fehlercodes.
  Neu emittieren: siehe Befehle im Kopf von `lift/run/Makefile` und `--shared --base --import-base --prefix` im Lifter.
- SD-Karte: `sdcard.sh` legt jetzt auch `Win/` und `lib/` dazu (ca. 8 GB).
- Rechenzeit: `Cpu *restrict c` in allen erzeugten Funktionen und `g_base` als Konstante (`-DLIFTED`) → PC-Benchmark
  10,65 → 9,4 ms CPU pro Frame (-12 %), Code ca. 14 % kürzer. Das neue nro (12:01) enthält das; auf der Konsole ungemessen.
- STATS zeigt jetzt je GL-Funktion Zeit und Aufrufzahl; der Konsolen-Profiler schreibt `profile-lr.bin` (Rücksprung der
  Systemaufrufe, `profile.py … log.txt profile-lr.bin`).
