# Switch (Atmosphère)

Bauen (nach `emit --all`, siehe `../Makefile`):

    tools/switch make -s -f lift/run/switch/Makefile -j6
    lift/run/switch/sdcard.sh

Den Ordner `build/nx/sdcard/switch/brutal` (ca. 4 GB) nach `sd:/switch/brutal`
kopieren. Die `.nro` und `Buddha.bin.x86` stammen aus dem eigenen Spiel: **nur für
die eigene Konsole, nicht weitergeben.**

Starten **als Anwendung**: beim Start eines beliebigen Spiels `R` gedrückt halten,
dann im Homebrew-Menü `brutal`. Aus dem Album heraus reicht der Speicher nicht.

Nach dem Lauf (auch nach einem Absturz) liegen in `sd:/switch/brutal/`:

- `log.txt`: Speicher, Fehler mit Aufrufstapel, alle 10 s Bilder und Zeichenaufrufe
- `stdout.txt`: Ausgaben des Spiels

Optional `env.txt` im selben Ordner, je Zeile `NAME=wert`: `FILES=1` (Dateizugriffe),
`TRACE=1` (alle Aufrufe, sehr langsam), `GLERR=1` (OpenGL-Fehler), `MEMORY=1`.

Stand: übersetzt und linkt; **auf der Konsole noch nie gelaufen.** Kein Ton.

- Die GL-Aufrufe laufen auf einem eigenen Thread (`gl/thread.c`, Kern 1); `GLTHREAD=0` in `env.txt` schaltet das ab. `NOFLUSH=1`: `glFlush` tut nichts (Versuch).
- `RES=960x540` in `env.txt`: das Spiel rechnet in dieser Auflösung (Standard 1280x720), das Fenster hat diese Größe. Die Konsole streckt es auf den ganzen Bildschirm; schneller wird das Spiel dadurch nicht.
- Im Log (`STATS`) stehen je 10 s `cpu:` (Anteil eines Kerns je Thread; Nummern wie in den Zeilen `thread n: entry`, 0 ist der Thread von main, `gl` der GL-Thread) und `audio:` (Menge, Spitzenpegel und Wartezeit der Tonausgabe).
- `FPS=0` in `env.txt` blendet die Bilder pro Sekunde aus, die oben links angezeigt werden (an der Switch standardmäßig an; unter Linux mit `FPS=1`).

## Profil auf der Konsole

`PROFILE=60` in `env.txt`: ab Sekunde 60 hält ein Hilfsthread alle 2 ms den Spiel-Thread an und merkt sich, wo er steht.
Alle 15 s werden `profile.bin` (Render-Thread) und `profile-others.bin` (übrige Threads) auf die Karte geschrieben.
Auswertung am PC: `tools/dev python3 -P lift/run/profile.py build/nx/brutal.elf log/profile.bin build/all/gen/names.tsv 40`.
Das Profil bremst das Spiel etwas; die FPS-Zahlen sind dabei nicht aussagekräftig.

## Ton

Der Ton kommt von den echten FMOD-Bibliotheken (`lib/libfmod*.so` im Spielordner), die zusammen mit dem Spiel nach C
übersetzt sind. Die Klangdaten liegen in `Win/Audio` (4 GB, aus dem GOG-Installer). Beides muss auf der SD-Karte im
Ordner `switch/brutal` liegen (`sdcard.sh` sammelt es). `NOSOUND=1` in `env.txt` lädt FMOD nicht (stumm, spart Rechenzeit). `GAMELANG=de` in `env.txt`: Deutsch für ein neues Profil (braucht `Data/UI/FrontEnd/Movies/DE/`; ein bestehendes Profil stellt man im Optionsmenü um).
`AUDIO=datei.wav` schreibt den Ton in eine Datei statt auf das Gerät (zum Prüfen).


**Multiplayer:** `STEAMSERVER=192.168.0.10:27020` in `env.txt` (Adresse des Rechners, auf dem `python3 tools/steamserver.py` läuft;
Konsole und Rechner im selben Netz) schaltet den Steam-Ersatz ein, `PLAYERNAME=Name` setzt den Namen. Im Menü Multiplayer → Custom
Match; „Invite Friends“ (Y) lädt alle ein, die gerade mit dem Server verbunden sind. Das Spiel legt Spielstände unter der Steam-Kennung
ab (`steamid.bin`), eine neue Kennung ist ein neues Profil; `STEAMID=76561197960265729` behält das alte. Siehe `docs/multiplayer.md`.
