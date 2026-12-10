# Android (arm64-v8a)

Der Android-Port ist dieselbe hochgezogene Spielversion wie auf der Switch und unter Linux: derselbe
Übersetzer, derselbe Loader, dieselbe GL-Schicht. Dazu kommt eine eigene Plattformschicht
(`lift/run/android/`) und eine App (`app/`) mit Launcher, berührbarem Pad und einem Editor dafür.

**Stand.** Der ganze native Teil ist geschrieben und lässt sich auf dem Entwicklungsrechner prüfen
(`sh lift/run/android/build.sh check`: Übersetzer erzeugen, Syntaxprüfung aller Dateien, die Shuffles des
erzeugten Codes unter gcc *und* clang — samt der
Argumentlisten der JNI-Funktionen gegen `NativeGame.kt`, was sonst erst auf dem Telefon als
`UnsatisfiedLinkError` auffällt —, 61 Einheitentests der Übersetzer, 17 des `NAME=WERT`-Parsers, gl4es für
den Host gebaut und die Klebeschicht gegen einen nachgebildeten Treiber ausgeführt — Namen, `GL4ES=0`,
Startreihenfolge). Der Kotlin-Teil der App wird gegen Nachbildungen der Android-Schnittstelle übersetzt
(`app/tools/check_kotlin.sh`, braucht `kotlinc`): 0 Fehler. Ein echtes Gerät hat bisher niemand
angefasst, und ein echtes GLES hat gl4es hier auch noch nicht gesehen — das ist der nächste Schritt.
Gebaut ist das APK inzwischen — auf einem GitHub-Runner, nicht hier (in dieser Umgebung gibt es kein NDK,
kein SDK und kein JDK): der Lauf im Abschnitt „Ohne eigenes SDK“ kam zweimal grün durch, mit `libbrutal.so`
im APK, `NEEDED` auf EGL und GLES, gl4es statisch darin. Auf einem Telefon ist es **noch nicht** gestartet
worden, und ein echtes GLES hat gl4es noch nicht gesehen; die folgenden Abschnitte sagen an den Stellen, wo
es keine Messung gibt, ausdrücklich „ungeprüft“.

## Bauen

Voraussetzungen: JDK 17, Android SDK (Plattform 34, Build-Tools) und NDK 27; am einfachsten Android Studio.
Der Container aus `tools/container` reicht **nicht**, dort fehlt das Android-SDK.

    # einmalig: das Spiel heben, wie für Linux und Switch (README)
    tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen

    sh lift/run/android/build.sh          # Wrapper, Syntaxprüfung, Tests, Gradle
    # app/game/build/outputs/apk/debug/game-debug.apk

### Ohne eigenes SDK: GitHub Actions

`.github/workflows/android.yml` baut das APK auf einem Runner — mit demselben `build.sh` und derselben
`game/build.gradle.kts`, die auch ein Mensch benutzt, nur mit JDK 17, SDK 34, NDK 27 und CMake 3.22.1 aus
dem Workflow. Zwei Aufgaben:

- **checks** (Sekunden, kein SDK): Wrapper, Syntaxprüfung samt JNI-Argumentlisten, 61 Einheitentests, 17
  Tests des Schalter-Parsers, gl4es für den Host gegen einen nachgebildeten Treiber, Kotlin gegen die
  Nachbildungen in `app/tools/stubs` — der ganze `build.sh check`.
- **apk** (Minuten): SDK, NDK, CMake, Gradle, `:game:assembleDebug` (oder `Release`, unsigniert). Vor Gradle
  wird das erzeugte C mit dem NDK-clang geprüft (`-fsyntax-only`, parallel): `test/ndk_probe.c` für die
  Formen, die der Heber schreibt, danach jede Datei aus `build/all/gen` — jede verschiedene Fehlermeldung
  kommt als Annotation mit Anzahl und Fundstelle, statt dass man nach vierzig Minuten den ersten Fehler
  sieht. Danach wird das Ergebnis geprüft: `libbrutal.so` muss im APK liegen,
  `libEGL.so`/`libGLESv2.so`/`libandroid.so`/`liblog.so` als `NEEDED` haben, und gl4es muss *in* der
  Bibliothek stecken (es ist statisch gelinkt). Das APK liegt danach als Artefakt `brutal-recomp-debug`
  beim Lauf.

**Das Spiel aus einem Link.** Der Workflow kann das Spiel selbst holen, wenn man es ihm sagt: „Run workflow“
hat dafür zwei Felder. In `game_url` gehört die Adresse der eigenen `Buddha.bin.x86` — ein *direkter*
Download-Link, keine Seite mit Anmeldung: bei Dropbox `?dl=1` anhängen, bei Google Drive die Datei „für jeden
mit dem Link“ freigeben, bei Yandex Disk den angebotenen „direkten Link“ nehmen. `game_sha256` ist optional
und prüft, dass der Link wirklich die erwartete Datei geliefert hat.

Die Laufseite ist öffentlich, also ist es der Link auch. Wer das nicht will, legt statt des Feldes das Secret
`GAME_URL` an (und bei Bedarf `GAME_SHA256`) — der Workflow nimmt beides, das Feld hat Vorrang.

Was dann passiert: der Job lädt die Datei nach `game/Buddha.bin.x86`, prüft an den ersten Bytes, dass es ein
32-Bit-x86-ELF ist (und meldet es mit einem Hinweis, wenn statt der Datei die Anmeldeseite eines
Share-Dienstes kommt), hebt sie mit demselben Heber wie Linux und Switch und baut das erzeugte C mit
`-DREQUIRE_GAME=ON` ins APK. Das Artefakt ist dann das vollständige APK. Mit dem echten Spiel sind das
Tausende von C-Dateien, mehrere Gigabyte Zwischenstände und entsprechend **viele Minuten**
NDK-Übersetzung (der Job hat `timeout-minutes: 300`); ohne Link baut derselbe Job in vier Minuten.

Die **Spieldaten** kommen davon unberührt weiterhin von Hand aufs Telefon (`OGL`, `Data`, `Linux`,
`Buddha.bin.x86`, siehe unten): sie sind zu groß und zu wenig teilbar, um sie ins APK zu legen, und der
Launcher sagt, wo er sie sucht. Und ein Artefakt aus einem Lauf *mit* Spiel enthält Spielcode: es ist für
den, dem die Kopie gehört, und wird nicht weitergegeben.

Wer den Weg nur ausprobieren will, ohne das Spiel: `game_url` = `fixture`. Dann baut der Job aus drei
Instruktionen ein winziges 32-Bit-ELF, hebt es und baut es ein — Heber, `REQUIRE_GAME=ON` und die
NDK-Übersetzung von erzeugtem C laufen also wirklich, nur mit einem Spiel, das nichts tut. Dieses APK
startet und hat nichts zu starten.

**Ohne alles davon** (kein Link, kein Spiel im Arbeitsverzeichnis) schreibt der Workflow eine leere Tabelle
hin (`build/all/gen/empty_game.c`, nur mit `-DREQUIRE_GAME=OFF`, das Gradle über `-PallowEmptyGame=true`
setzt): das APK installiert, startet, fragt nach den Spieldaten — und hat dann nichts zu starten. Es beweist,
dass die Android-Schicht baut und linkt.

Ein Lauf per `push` (also jeder normale Commit) holt **nie** das Spiel, auch nicht mit gesetztem Secret: ein
paar Minuten Bauzeit und ein Artefakt mit fremdem Spielcode an jedem Commit wären beides falsch. Das Spiel
kommt nur, wenn jemand den Workflow startet und es verlangt.

Die Versionen im Workflow (JDK 17, Gradle 8.7, SDK 34, NDK 27.0.12077973, CMake 3.22.1, Kotlin 2.0.20)
stehen dort in einem `env`-Block und sind dieselben, die `app/build.gradle.kts` und `game/build.gradle.kts`
festlegen; ändert sich dort etwas, gehört es hierher mit.

**Gelaufen ist er.** Der erste Lauf war rot, und zwar zu Recht: zwei Host-Prüfungen waren nur grün, weil
dieser Arbeitsbaum die Header von früheren Sitzungen hatte (`EGL/eglext.h` fehlte in der Sammelliste, und
dem gl4es-Bau fehlte der Pfad zu den `android/`-Ersatzheadern), und der Syntaxprüfung fehlte `-DANDROID`, so
dass sie `EGLNativeWindowType` als `khronos_uintptr_t` statt als `struct ANativeWindow *` sah — auf gcc 12
eine Warnung, auf gcc 14, das der Runner hat, ein Fehler. Alle drei sind behoben (die Header liegen jetzt in
`test/khronos`, die Prüfung definiert `ANDROID` wie der NDK-Compiler und hat die gcc-14-Verschärfungen
eingebaut). Danach: **checks grün, APK-Job grün**, 1,9 MB Artefakt `brutal-recomp-debug` — der NDK-Build mit
CMake, gl4es, JNI und Wrappern läuft also wirklich, zum ersten Mal auf einer Maschine mit NDK. Das APK liegt
beim Lauf unter „Artifacts“.

Ohne Gradle auf der Kommandozeile: den Ordner `app/` in Android Studio öffnen, es legt den Wrapper und die
`local.properties` selbst an, und baut mit „Run“. Aufgaben und Varianten:

- `gradle :game:assembleDebug` — Debug-APK (`-O1`, mit Debug-Symbolen),
- `gradle :game:assembleRelease` — Release (`-O3`, ungezeichnet; zum Verteilen einen Schlüssel eintragen),
- `gradle :game:assembleDebug -Pandroid.injected.build.abi=arm64-v8a` — nur arm64, wenn Splits stören.

Die App ist **nur für arm64-v8a** gebaut (`abiFilters`). Das ist keine Bequemlichkeit: der Gastadressraum
liegt bei `GUEST_BASE = 0x2000000000`, also jenseits der 4 GB, die ein 32-Bit-Prozess hat. Jedes 64-Bit-Telefon
ab Android 8 (API 26, AAudio) ist damit abgedeckt; x86_64-Geräte (Emulator) gehen mit, sobald man
`x86_64` in `abiFilters` ergänzt.

## Spieldaten

Das APK enthält nichts vom Spiel. Der Launcher prüft, ob im App-Verzeichnis liegt, was `Buddha.bin.x86`
zum Starten braucht (`Buddha.bin.x86`, `OGL`, `Data`, `Linux`), und zeigt den Pfad an:

    Android/data/dev.brutal.recomp/files/game/

Dorthin kommt der Inhalt des GOG-Ordners, und dafür gibt es im Launcher einen Knopf: **„Импортировать данные
игры“ / „Import game data“**. Er öffnet die Ordnerauswahl des Systems (Storage Access Framework) — damit
erreicht man eine SD-Karte, einen USB-Stick, „Downloads“, alles, was das Telefon lesen kann, ohne
Speicherberechtigung — und kopiert den gewählten Ordner rekursiv nach `files/game`, die Struktur bleibt.

Dabei gilt:

- Gesucht wird die Spielordner bis zu drei Ebenen unter dem gewählten Ordner (erkannt an `Buddha.bin.x86`,
  oder an mindestens zwei von `OGL`, `Data`, `Linux`) — wer versehentlich den Überordner oder die Wurzel des
  Sticks wählt, landet trotzdem richtig; findet sich nichts, sagt der Launcher das, statt zu kopieren.
- Vor dem Kopieren wird die Größe aufsummiert und mit dem freien Platz verglichen; reicht er nicht, wird
  gar nicht erst angefangen (`нужно X, свободно Y`).
- Eine Datei, die schon mit derselben Größe da ist, wird übersprungen — ein abgebrochener Import lässt sich
  also billig wiederholen. Geschrieben wird als `NAME.part` und erst danach umbenannt, damit eine halbe
  Kopie nie wie eine ganze aussieht (dieselbe Methode wie beim Download im Workflow).
- Der Knopf wird während des Kopierens zur Abbruch-Taste, darunter läuft der Stand mit (Dateien, Größe, die
  aktuelle Datei); danach steht dort, was kopiert, übersprungen und was nicht gegangen ist.
- „Проверить снова“ / „Check again“ gibt es nicht: der Launcher prüft beim Zurückkommen und nach jedem
  Import selbst.
- Groß- und Kleinschreibung ist egal (`buddha.bin.x86`, `ogl`): eine Kopie, die über Windows oder von Hand
  entstanden ist, wird genauso erkannt. Findet sich nichts, nennt die Meldung, was im gewählten Ordner
  tatsächlich liegt, statt nur „kein Spiel“.

Der Knopf ist auch dann da, wenn die Daten schon liegen: ein zweiter Import ergänzt oder ersetzt einzelne
Dateien und überspringt alles, was schon mit derselben Größe da ist.

## Journal: ansehen und weitergeben

**„Журнал“ / „Log“** im Launcher zeigt die letzten 400 Zeilen von `files/log.txt` — dorthin schreibt die
Laufzeit alles (`platform.c` legt `stdout` und `stderr` dorthin um, also auch, was gl4es und der Treiber
sagen). Im Fenster gibt es **„Копировать“ / „Copy log“**: der gezeigte Text geht in die Zwischenablage, mit
einer kurzen Bestätigung. Ein Foto vom Bildschirm verliert die Zeilenumbrüche und lässt sich nicht
durchsuchen; der kopierte Text lässt sich in eine Nachricht einfügen.

Wenn ein **Shader** nicht durchgeht, ist die Treibermeldung allein wenig wert: sie nennt eine Zeile im
*übersetzten* Shader, den man nicht sieht. Dafür gibt es unter **Grafik** den Schalter **„Подробный журнал
шейдеров“ / „Shader sources in the log“** (`LIBGL_DBGSHADERCONV=15`): gl4es schreibt dann jeden Shader, den
es übersetzt, und das Ergebnis der Übersetzung ins Journal. Das wird schnell groß — einschalten, die
problematische Stelle anspielen, ausschalten, Journal kopieren.

Nichts wird entpackt oder umgewandelt; vier Gigabyte Videos und Musik bleiben, wo sie sind. Der zweite
Speicherort, den man von Apps kennt (`/sdcard/Android/data/...`), braucht ab Android 11 keinen Zugriff auf
den ganzen Speicher — deshalb liegt das Spiel dort und nicht in `/sdcard/game`. Kopieren über USB-MTP oder
einen Dateimanager geht weiterhin, der Knopf ist die bequemere Variante.

## Grafik: Desktop-OpenGL auf OpenGL ES 3.0 — mit gl4es

Das Spiel will Desktop-GL 2.x mit Kompatibilitätsprofil: GLSL 1.20, ARB-Assemblerprogramme
(`glProgramStringARB`), die Fixed-Function-Pipeline, Matrixstapel, `glAlphaFunc`, `glMapBuffer`,
`glXGetProcAddressARB`. Ein Telefon hat GLES 3.0 und sonst nichts.

Vorne steht jetzt **gl4es** (`third_party/gl4es`, MIT, Version 1.1.7, Commit in `VENDOR.md`): dieselbe
Bibliothek, mit der Emulatoren und andere Ports alte Spiele auf GLES bringen. Sie deckt genau das ab, was
dieses Spiel braucht — die Fixed-Function-Pipeline samt Licht, Nebel, TexEnv, die Matrixstapel, die
ARB-Assemblerprogramme (über einen eigenen Konverter nach GLSL), GLSL 1.10/1.20 (über `shaderconv.c`) und
komprimierte Texturen (S3TC/DXT wird selbst entpackt).

Wie gl4es hier eingebunden ist, ist wichtig für den Rest des Ports:

- **statisch, ohne eigenen Loader und ohne eigenes EGL.** Kontext und Oberfläche gehören weiter
  `gl/egl_android.c`: die Activity gibt ein Fenster, es verschwindet und kommt wieder, der Puffer wird vom
  Compositor skaliert. gl4es bekommt die GLES-Einstiegspunkte von uns
  (`set_getprocaddress(eglGetProcAddress)`) und die Größe des Puffers über `set_getmainfbsize()`
  — die Zeichenfläche (`RES`), nicht das Fenster, denn auf dem Telefon sind das zwei verschiedene
  Größen. Um den Bildwechsel herum ruft `window.c` `gl4es_pre_swap()`/`gl4es_post_swap()`; nur damit
  funktioniert der Schalter `LIBGL_FB`, bei dem gl4es einen eigenen Puffer hält und ihn selbst
  auf den Bildschirm kopiert.
- **gestartet wird es erst, wenn ein Kontext current ist** (`android_gl4es_init()`, aufgerufen aus
  `make_current()` in `gl/real.c`), weil gl4es beim Start den Treiber abfragt. Die Namen, die das Spiel
  beim Laden auflöst, beantwortet vorher schon die statische Tabelle von gl4es.
- **gl4es erfährt, welche GLES der Kontext wirklich ist.** Der Kontext wird mit
  `EGL_CONTEXT_CLIENT_VERSION 3` angefordert (`gl/real.c`), gl4es war aber mit `DEFAULT_ES=2`
  gebaut (jetzt `DEFAULT_ES=3`) — und der Unterschied ist auf einem ES-3-Treiber nicht kosmetisch: `GL_EXT_draw_buffers`
  ist in ES 3.00 **Kern** und steht deshalb nicht in der Erweiterungsliste, gl4es zählt es nur über
  seinen „ES 3 oder neuer“-Zweig (`hardext.c`), und mit „ES 2“ bleibt `hardext.maxdrawbuffers` auf 1.
  Daran hängen in `shaderconv.c` zwei Dinge: ob `gl_FragData` erlaubt wird und ob
  `#extension GL_EXT_draw_buffers : enable` in den Shader kommt. Bei einer Puffergröße tut es
  keins von beidem, der Shader geht trotzdem mit `gl_FragData[1]` an den Treiber, und Adreno — das
  `gl_FragData` auf die Zahl der Puffer bemisst — antwortet
  `ERROR: 0:120: '[' : array index out of range '1'` und übersetzt gar nichts. Genau das stand im
  Journal vom Telefon — achtmal, in verschiedenen Zeilen des übersetzten Shaders.
  Wichtig: Diese gl4es-Revision akzeptiert für `LIBGL_ES` ausdrücklich nur 1 und 2;
  der Wert 3 benutzt `DEFAULT_ES`. Deshalb müssen **auch die Compilerflags** 3 vorgeben.
  Nur die Umgebungsvariable zu setzen hat den Fehler nicht behoben.
  Die Klebeschicht setzt vor `initialize_gl4es()` `LIBGL_ES` aus `GL_VERSION` des aktuellen
  Kontexts (`3` für ES 3.x, `2` sonst), wenn es nicht schon gesetzt ist. Im Journal steht dann
  `gl4es: LIBGL_ES=3 (the driver says 'OpenGL ES 3.2 v1.r32p1')`. Ein eigener Wert in `gl_env.txt`
  gewinnt; wenn ein Treiber mit `LIBGL_ES=3` etwas falsch macht, ist `LIBGL_ES=2` der Rückweg.
  Auf dem Entwicklungsrechner ist davon zweierlei geprüft: die Abbildung von `GL_VERSION`
  (`gl4es_es_level()`) und die Folge in der Übersetzung selbst
  (`test/gl4es/shaderconv_check.c`: ein Vier-Ziel-Shader bekommt mit vier Puffern die
  Erweiterung, mit einem nicht). Das Verhalten eines echten Treibers bleibt offen.
  Beim Start steht im Journal, was gl4es zu wissen glaubt:
  `gl4es: LIBGL_ES=3, draw buffers 4, colour attachments 4` — und, falls es schiefgeht,
  `gl4es: only one draw buffer — a shader that writes gl_FragData[1] will fail …`.

- **`gl_address()` fragt gl4es zuerst**, dann den Treiber. Was gl4es nicht kennt (reines GLES 3.0 wie
  `glBlitFramebuffer`), kommt unverändert vom Treiber — es geht also nichts verloren, was vorher ging.

Die eigene Übersetzung (`gl/glsl120_es300.c` GLSL 1.20 → ES 3.00, `gl/arbprog.c` ARB → GLSL ES, `gl/compat.c`
Matrixstapel/Alpha-Test/Puffer) bleibt im Baum und ist der **Rückfallweg**: `GL4ES=0` in der Umgebung schaltet
sie wieder nach vorne, ohne Neubau. Beide Wege werden gebaut; die Entscheidung fällt beim Start
(`gl4es_glue.c`).

Was in beiden Fällen gleich bleibt: der Zustandsfilter (`gl/cache.c`, spart ca. 11.400 von 29.000 Aufrufen je
Bild) und die Warteschlange (`gl/thread.c`) — derselbe Code wie auf der Switch, nur gegen GLES statt gegen
Desktop-GL.

### Grafik-Einstellungen im Launcher

Was man ohne Datei und ohne Neubau umstellen kann, steht im Launcher unter **Grafik**. Die Voreinstellungen
sind die, mit denen der Port gemessen wurde; alles andere ist ein „probier das, wenn es auf diesem Treiber
langsam ist oder falsch aussieht“ und keine Voraussetzung:

| Einstellung | Schalter | was es tut |
|---|---|---|
| Übersetzer | `GL4ES=0` | gl4es oder die eingebaute Übersetzung davor |
| Puffer | `LIBGL_FB=1`, `=2` | gl4es zeichnet in einen eigenen Puffer (mit oder ohne FBO) und kopiert ihn selbst auf den Bildschirm; auf manchen Treibern schneller, auf anderen langsamer |
| Texturgröße | `LIBGL_SHRINK=2`, `=5` | Texturen über 512 halbieren oder auf 256 begrenzen: weniger Speicher, weniger Bandbreite, Ladezeit, gröberes Bild |
| Nebel je Vertex | `LIBGL_VERTEXFOG=1` | billiger als je Pixel, gröber |
| Vertex-Puffer | `LIBGL_USEVBO=0` | Rückfall für Treiber, denen mit Puffern Geometrie verloren geht |
| Zustandsfilter | `GLCACHE=0` | schaltet den Filter in `gl/cache.c` ab, der 11.400 von 29.000 Aufrufen je Bild spart — nur zum Fehlersuchen |
| GL-Fehler prüfen | `LIBGL_NOERROR=1` | `glGetError()` sagt immer „kein Fehler“, ohne den Treiber zu fragen |
| glFlush überspringen | `NOFLUSH=1` | auf der Switch 15 FPS langsamer, also nur zum Ausprobieren |
| Shader-Quellen ins Journal | `LIBGL_DBGSHADERCONV=15` | jeder übersetzte Shader und sein Ergebnis landen im Journal; groß, aber die einzige Art zu sehen, welche Zeile ein Treiber abgelehnt hat |

Der Launcher schickt diese Einstellungen als `NAME=WERT`-Text über JNI (`configure`, `android_config.switches`),
`platform.c` setzt daraus die Umgebung, und `env.c` ist der Parser für beide Wege. Nur was vom Standard
abweicht, wird überhaupt gesendet — das Log bleibt lesbar. Die Auflösung, der GL-Thread, Vsync und der
FPS-Zähler haben eigene Felder, weil sie auch eigene Wege im Laufzeitsystem haben.

### Schalter, die man auf dem Telefon ausprobieren kann

Für alles, was der Launcher nicht zeigt — und für alles, was man schnell wieder vergessen will — liest
`platform_start()` die Datei **`gl_env.txt`** im Spielordner
(`Android/data/dev.brutal.recomp/files/game/gl_env.txt`), eine `NAME=WERT`-Zeile je Schalter. Sie wird nach
den Einstellungen des Launchers gelesen, gewinnt also gegen sie:

    GL4ES=0            # die eingebaute Übersetzung statt gl4es
    NOFLUSH=1          # glFlush nicht weiterreichen (auf der Switch war das 15 FPS langsamer!)
    RES=960x540        # kleinere Zeichenfläche, unabhängig von der Einstellung
    STATS=1 GLCACHE=0 GLTIME=1
    FPS=1

    LIBGL_FB=1         # gl4es hält einen eigenen Puffer und kopiert ihn selbst auf den Bildschirm
    LIBGL_FB=2         # dasselbe über ein FBO (der Standardweg von gl4es auf dem PC)
    LIBGL_NOBANNER=1   # das gl4es-Startprotokoll abschalten
    LIBGL_SHRINK=2     # Texturen über 512 Pixel halbieren (Speicher, Bandbreite, Ladezeit)
    LIBGL_USEVBO=1     # die Vertex-Array-Emulation über Puffer laufen lassen (Standard)
    LIBGL_VERTEXFOG=1  # Nebel je Vertex statt je Pixel
    LIBGL_FPS=1        # gl4es zählt selbst mit (zusätzlich zum Launcher-Zähler)
    LIBGL_SILENTSTUB=0 # die Namen mitschreiben, die gl4es nicht kennt
    LIBGL_ES=2         # gl4es sagen, es sei ES 2.0 — die Klebeschicht setzt das selbst aus GL_VERSION

Die erste Gruppe sind unsere Schalter, die zweite die von gl4es (`LIBGL_*`); es gibt dort noch ein paar
Dutzend mehr (siehe `USAGE.md` im gl4es-Verzeichnis). `LIBGL_FB` ist der interessanteste: der Standard ist
`0` (direkt in die Oberfläche, die das Android-Fenster ist), und ob ein eigener Puffer auf einem bestimmten
Telefon schneller ist, muss man messen — deshalb steht er hier.

Jede Zeile, die angenommen wird, landet im Log (`env: LIBGL_FB=2`), damit man später weiß, was gesetzt war;
eine Zeile ohne `=`, eine mit einem zweiten `=` (zwei Schalter in einer Zeile) oder eine, die mit `#`
anfängt, wird übergangen. Der Parser (`env.c`) hat seinen eigenen Test auf dem Entwicklungsrechner
(`test/env_check.c`, 17 Fälle: Semikolon und Zeilenumbruch als Trenner, `
` von Windows, Kommentare,
Leerzeichen um das `=`). Nach einer Änderung die App neu starten.

### Was noch von uns ist

Der Zustandsfilter und die Warteschlange (oben), die EGL-Oberfläche samt Neuanlage nach Home/Display aus, die
Puffer-Geometrie (Bildgröße ≠ Fenstergröße), die Fehlerberichterstattung (`gl: error … after …`), und alles,
was kein GL ist: Ton, Eingabe, Threads, JNI.

**Bildgröße.** Das Spiel zeichnet bei `RES` (z. B. 1600x720), nicht in der Größe des Fensters. Der Puffer wird
per `ANativeWindow_setBuffersGeometry` auf diese Größe gesetzt, der Compositor zieht ihn über die Ansicht —
wie eine Konsole, die 720p auf den Fernseher skaliert. Das Seitenverhältnis ist das des Telefons, nicht 16:9:
ein 20:9-Gerät bekommt 1600x720 statt eines gestauchten 1280x720. Die kurze Seite ist die Zielgröße
(540/720/900/1080), die lange folgt dem Bildschirm und ist bei 1920 gedeckelt.

## Leistung

Gemessen ist bisher nur die Switch (`docs/stand.md`): 25–30 Bilder je Sekunde in der ersten Mission, bei
ca. 29.000 GL-Aufrufen und 540–1090 Zeichenaufrufen je Bild. Auf dem PC kostet ein Bild 7,4 ms CPU. Daraus
folgt für das Telefon:

- **Das Spiel hängt an der CPU und an der Zahl der GL-Aufrufe, nicht an der GPU.** Eine kleinere Auflösung
  bringt deshalb wenig (auf der Switch: 640x360 ohne Gewinn); sie kostet aber auch nichts, und sie spart
  Füllrate und Wärme, also Taktdrosselung. Deshalb ist „Auto“ 540 oder 720.
- **Der GL-Thread ist der größte Einzelgewinn**, den es hier gibt: auf der Switch 18–26 → 26–30
  Bilder, weil der Treiber auf einem Kern arbeitet, während das Spiel auf einem anderen weiterläuft. Auf
  Android ist er voreingestellt an (`glThread`), und die Threads werden auf die schnellen Kerne gelegt
  (`platform_thread()` in `platform.c`).
- **Der Zustandsfilter spart ca. 11.400 von 29.000 Aufrufen** je Bild — relativ umso mehr, je teurer ein
  Treiberaufruf ist, und ein Telefon-Treiber ist teurer als ein PC-Treiber.
- **`NOFLUSH` bleibt aus.** Auf der Switch hat es 15 Bilder gekostet (28–29 → 13–17); es gibt keinen Grund
  anzunehmen, dass Android anders reagiert.

**Was das heißt, ehrlich gesagt:** „alle 64-Bit-Telefone, stabile 60 fps“ lässt sich nicht versprechen. Das
Spiel ist auf einem PC 7,4 ms CPU je Bild — ein großes Telefon schafft das in einem Kern knapp, ein kleines
nicht. Was der Port tut, ist alles, was ohne Eingriff ins Spiel möglich ist: GL-Aufrufe auf einen eigenen
Thread, Zustandsfilter, kleineres Renderziel, Thread-Affinität, Shader-Cache, VSync. Was man messen kann:

    adb logcat -s brutal brutal-gl brutal-jni    # Gerät, Bildgröße, GLES-Version, Fehler
    # STATS ist an: alle 10 s "stats: … frames, … draw calls, … ms CPU per frame"
    # und "frame … ms: GL calls …, swap …, game …" sowie "cpu: …% of one core"

Wenn die Zeile „ms CPU per frame“ über 16,6 liegt, sind 60 fps nicht drin — dann hilft nur noch weniger
Auflösung (Füllrate/Wärme) oder ein schnelleres Gerät. Der Zähler im Launcher („Frames per second“) zeigt
dieselbe Zahl im Bild.

Einstellungen, die der Launcher kennt (in `Settings.kt`, gespeichert in SharedPreferences): Auflösung,
GL-Thread, VSync, Bericht, FPS-Zähler — und seit dem Grafik-Abschnitt der Übersetzer, der Puffer, die
Texturgröße und fünf Schalter der GL-Schicht (oben beschrieben). Die drei, mit denen man bei zu wenigen
Bildern anfangen sollte, sind in dieser Reihenfolge: **Texturgröße** (spart Bandbreite und Wärme, kostet
Bildschärfe), **Puffer** (auf manchen Treibern ein zweistelliger Prozentwert, auf anderen ein Rückschritt —
ausprobieren, nicht raten) und **Nebel je Vertex** (billiger, fällt beim Spiel kaum auf). Der Rest ist
entweder Fehlersuche (Zustandsfilter, glFlush, GL-Fehler) oder Rückfall für kaputte Treiber (Vertex-Puffer,
der eingebaute Übersetzer).

## Braucht es ETC2?

**Nein.** Die Spieledaten sind nicht GPU-komprimiert: es kommen RGBA-, BGRA- und Luminanz-Texturen über
`glTexImage2D`/`glTexSubImage2D` an, keine DXT/S3TC- und keine ETC-Konstanten (`docs/formats.md`). ETC2 wäre
also keine Voraussetzung für die Richtigkeit — und es ist ohnehin keine Hürde: GLES 3.00 **verlangt** ETC2,
jedes Gerät mit GLES 3.0 kann es.

Was tatsächlich vorkommen kann, ist S3TC/DXT (`0x83F0–0x83F3`, `0x86B0–0x86B3`): die Formate, die das Spiel
für Desktop-GL kennt. Mit gl4es entpackt gl4es selbst (`decompress.c`); im Rückfallweg tut es `gl/formats.c`.
Ein ETC2-Kompressionsschritt beim Laden wäre eine mögliche spätere Optimierung (weniger Bandbreite, weniger
Speicher), aber er ändert nichts an der Bildrate: das Spiel wartet nicht auf Texturen.

## Steuerung

Das Pad liegt als `TouchControlsView` über dem Bild und schickt **einen** JNI-Aufruf je Berührungsereignis,
nicht je Bild. Es zeichnet nur, wenn sich etwas ändert; ein ruhender Finger kostet nichts.

- Standardlayout: linker Stick unten links, rechter Stick für die Kamera, A/B/X/Y als Raute rechts,
  LB/RB oben an den Ecken, Start/Zurück oben in der Mitte. Alles in Bruchteilen des Bildschirms, also auf
  jedem Gerät an derselben Stelle.
- **Editor** („Сенсорное управление“ im Launcher, oder Pause → Steuerung): Ziehen verschiebt, „+“/„−“
  ändern die Größe des zuletzt berührten Elements, „Сбросить“ stellt das Standardlayout her. Gespeichert wird
  `files/controls.json`; das Format ist eine Liste von `{type, x, y, r, code, label}`.
- **Physisches Pad**: Die Activity übersetzt Key- und Motion-Events in dieselben SDL-Nummern (A0 … RB10,
  D-Pad 11–14, Achsen 0–5). Liegt ein echtes Pad an, hat es Vorrang vor dem Overlay (`input.c`) — das Overlay
  bleibt sichtbar, wird aber ignoriert, so wie man es erwartet.
- Sticks haben eine Totzone von 14 % und eine quadratische Kennlinie; ganz ausgelenkt lösen sie L3/R3 aus.

## Ton

AAudio, 48 kHz stereo, Puffer von 4096 Frames (ca. 150 ms Vorlauf, 20 ms Timeout beim Schreiben).
Aussetzer werden gezählt und im Zehn-Sekunden-Bericht gemeldet (`android_audio_stats()`), nicht verschluckt.

## Was noch offen ist

- **Bauen und messen auf echter Hardware** — der nächste Schritt, und der einzige, der wirklich fehlt.
- gl4es läuft auf einem Telefon noch gegen keinen echten Treiber: die Startreihenfolge und die Namen sind
  geprüft, das Zeichnen nicht. Wenn etwas nicht stimmt, ist `GL4ES=0` der erste Gegentest (dann zeichnet
  die eingebaute Übersetzung), und `LIBGL_NOBANNER=0` plus `adb logcat -s brutal-gl4es LIBGL` zeigt, was
  gl4es vom Treiber sieht.
- Videos ohne Ton, kein Online-Mehrspieler: dieselben Lücken wie auf der Switch (Steam fehlt).
- Der Pause-Knopf schickt dem Spiel „Start“, weil das Spiel seinen eigenen Pausenmenü-Zustand besitzt; ein
  echtes Anhalten des Spielthreads gibt es nicht.
- Ein paar ARB-Programme und Erweiterungen bleiben ohne Entsprechung; das Log sagt welche, mit Zähler je Bild.

### Vollständiges Journal auf dem Telefon speichern

Im Launcher gibt es **„Сохранить полный лог“ / „Save full log“**, auch im
Journal-Dialog. Die System-Dateiauswahl fragt nach dem Ziel, beispielsweise
Downloads/brutal-log.txt. Exportiert wird die gesamte interne `log.txt` per Stream,
nicht nur die 400 Zeilen der Vorschau und Zwischenablage. Root, ADB und zusätzliche
Speicherberechtigungen sind nicht erforderlich. Abbrechen verändert das interne
Journal nicht; Schreibfehler werden angezeigt. Bei einem Schreibfehler kann die
Zieldatei unvollständig sein; dann erneut exportieren.

Das laufende Journal bleibt intern unter `context.filesDir/log.txt` und liegt
**nicht** neben `Android/data/dev.brutal.recomp/files/game`. Die Exportfunktion
wurde noch nicht auf einem Telefon getestet und behebt den Spielabsturz nicht.
