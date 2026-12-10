# Android (arm64-v8a)

Der Android-Port ist dieselbe hochgezogene Spielversion wie auf der Switch und unter Linux: derselbe
Übersetzer, derselbe Loader, dieselbe GL-Schicht. Dazu kommt eine eigene Plattformschicht
(`lift/run/android/`) und eine App (`app/`) mit Launcher, berührbarem Pad und einem Editor dafür.

**Stand.** Der ganze native Teil ist geschrieben und lässt sich auf dem Entwicklungsrechner prüfen
(`sh lift/run/android/build.sh check`: Übersetzer erzeugen, Syntaxprüfung aller Dateien, 61 Einheitentests).
Der Kotlin-Teil der App wird dabei gegen Nachbildungen der Android-Schnittstelle übersetzt
(`app/tools/check_kotlin.sh`, braucht `kotlinc`): 0 Fehler. Ein echtes Gerät hat bisher niemand angefasst.
Ein APK wurde hier **nicht** gebaut und das Spiel auf keinem Telefon gestartet — in dieser Umgebung gibt es
kein NDK, kein SDK und kein JDK. Was fehlt, ist ein Rechner mit Android Studio, nicht Code. Die folgenden
Abschnitte sagen deshalb an den Stellen, wo es noch keine Messung gibt, ausdrücklich „ungeprüft“.

## Bauen

Voraussetzungen: JDK 17, Android SDK (Plattform 34, Build-Tools) und NDK 27; am einfachsten Android Studio.
Der Container aus `tools/container` reicht **nicht**, dort fehlt das Android-SDK.

    # einmalig: das Spiel heben, wie für Linux und Switch (README)
    tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen

    sh lift/run/android/build.sh          # Wrapper, Syntaxprüfung, Tests, Gradle
    # app/game/build/outputs/apk/debug/game-debug.apk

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

Dorthin kopiert man den Inhalt des GOG-Ordners (USB-MTP oder ein Dateimanager). Nichts wird entpackt oder
umgewandelt; vier Gigabyte Videos und Musik bleiben, wo sie sind. Der zweite Speicherort, den man von Apps
kennt (`/sdcard/Android/data/...`), braucht ab Android 11 keinen Zugriff auf den ganzen Speicher — deshalb
liegt das Spiel dort und nicht in `/sdcard/game`.

## Grafik: Desktop-OpenGL auf OpenGL ES 3.0

Das Spiel will Desktop-GL 2.x mit Kompatibilitätsprofil: GLSL 1.20, ARB-Assemblerprogramme
(`glProgramStringARB`), `glAlphaFunc`, Matrixstapel, `glMapBuffer`, `glXGetProcAddressARB`. Ein Telefon hat
GLES 3.0 und sonst nichts. Drei Schichten lösen das:

1. **`gl/glsl120_es300.c`** — GLSL 1.20 nach GLSL ES 3.00: `attribute`/`varying`, `gl_FragColor`,
   `texture2D`, `#version`, Präzisionsangaben, Integer-Literale.
2. **`gl/arbprog.c`** — ARB-Assembler nach GLSL ES 3.00: Quell- und Zieloperanden, Masken, Satelliten,
   `PARAM`/`ATTRIB`/`OUTPUT`/`TEMP`, die Matrix- und Umgebungsparameter. Ergebnis wird als Programm mit
   einem Namen ab `0x40000000` gehalten, damit das Spiel seine Programme wiedererkennt.
3. **`gl/compat.c`** — der Zustand, den ES nicht hat: Matrixstapel (als `uniform mat4 arb_matrix0..3`,
   die Zeilen als `vec4`), `glAlphaFunc` (als Uniform im erzeugten Shader), `glMapBuffer`/`glGetBufferSubData`
   über einen Schatten, `glGet*`-Abfragen, Formatübersetzung. Was gar nicht geht, wird **gezählt und
   gemeldet** statt still verschluckt: `gl_compat_report()` schreibt es alle zehn Sekunden ins Log
   („not emulated: … calls per frame“).

Der Zustandsfilter (`gl/cache.c`) und die Warteschlange (`gl/thread.c`) sind derselbe Code wie auf der Switch;
auf Android laufen sie gegen GLES statt gegen Desktop-GL.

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
GL-Thread, VSync, Bericht, FPS-Zähler. Mehr braucht es nicht, und jede davon ist ein bekannter Schalter aus
`docs/stand.md`.

## Braucht es ETC2?

**Nein.** Die Spieledaten sind nicht GPU-komprimiert: es kommen RGBA-, BGRA- und Luminanz-Texturen über
`glTexImage2D`/`glTexSubImage2D` an, keine DXT/S3TC- und keine ETC-Konstanten (`docs/formats.md`). ETC2 wäre
also keine Voraussetzung für die Richtigkeit — und es ist ohnehin keine Hürde: GLES 3.00 **verlangt** ETC2,
jedes Gerät mit GLES 3.0 kann es.

Was tatsächlich vorkommen kann, ist S3TC/DXT (`0x83F0–0x83F3`, `0x86B0–0x86B3`): die Formate, die das Spiel
für Desktop-GL kennt. `gl/formats.c` dekodiert sie nach RGBA8 und schreibt eine Zeile ins Log; andere
komprimierte Formate werden als nicht unterstützt gemeldet, statt als schwarze Textur zu enden. Ein
ETC2-Kompressionsschritt beim Laden wäre eine mögliche spätere Optimierung (weniger Bandbreite, weniger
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
- Videos ohne Ton, kein Online-Mehrspieler: dieselben Lücken wie auf der Switch (Steam fehlt).
- Der Pause-Knopf schickt dem Spiel „Start“, weil das Spiel seinen eigenen Pausenmenü-Zustand besitzt; ein
  echtes Anhalten des Spielthreads gibt es nicht.
- Ein paar ARB-Programme und Erweiterungen bleiben ohne Entsprechung; das Log sagt welche, mit Zähler je Bild.
