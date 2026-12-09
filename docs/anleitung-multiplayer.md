# Anleitung: Multiplayer mit eigenem Server

Das Spiel redet für Mehrspieler normalerweise mit Steam. Hier übernimmt ein kleiner eigener Server diese Rolle:
Lobbys und Weitergabe der Spielpakete. Alle Mitspieler verbinden sich mit demselben Server.

Stand: am PC mit zwei Instanzen geprüft (Lobby, Einladung, Beitritt, Partie startet). Auf der Konsole noch nicht.

## 1. Server starten

Auf einem Rechner, den alle Mitspieler erreichen (im Heimnetz: irgendein PC; übers Internet: Port freigeben).
Nötig ist nur Python 3, keine Zusatzpakete:

    python3 tools/steamserver.py --port 27020

Es erscheint `steam server on 0.0.0.0:27020`. Der Server schreibt, wer sich verbindet, welche Lobbys entstehen
und wer einlädt oder beitritt. Er speichert nichts; Strg+C beendet ihn, alle Lobbys sind dann weg.

Die Adresse des Rechners im Heimnetz findest du mit `ip a` (Linux) oder in den Netzwerkeinstellungen
(zum Beispiel `192.168.0.10`).

## 2. Spiel einrichten

**Switch:** in `sd:/switch/brutal/env.txt` (eine Zeile je Eintrag, Datei neu anlegen, falls es sie nicht gibt):

    STEAMSERVER=192.168.0.10:27020
    PLAYERNAME=DeinName

Die Konsole muss im selben WLAN sein (oder der Server aus dem Internet erreichbar). Spiel starten, fertig.

**PC (Linux, `lift/run/linux/run.sh`):** vor dem Start in der Umgebung setzen:

    STEAMSERVER=192.168.0.10:27020 PLAYERNAME=DeinName lift/run/linux/run.sh

Ohne `STEAMSERVER` bleibt Steam wie bisher eine Attrappe und Mehrspieler geht nicht.

Jeder Mitspieler braucht einen **eigenen Namen** (`PLAYERNAME`) und eine **eigene Kennung**. Die Kennung wird beim
ersten Start in der Datei `steamid.bin` im Spielordner erzeugt und bleibt danach gleich. Zwei Geräte dürfen nie
dieselbe Kennung haben; wer den Spielordner kopiert, löscht `steamid.bin` in der Kopie.

**Spielstände:** das Spiel legt Spielstände unter der Steam-Kennung ab. Eine neue Kennung ist ein neues, leeres
Profil. Wer sein altes Profil weiterbenutzen will, setzt `STEAMID=76561197960265729` (nur auf einem Gerät!).

## 3. Eine Partie spielen

1. Beide Spieler starten das Spiel, Start drücken, im Menü zur Seite **Multiplayer** blättern (rechts).
2. Der Gastgeber wählt **Custom Match**. Es erscheint die Lobby mit den zwei Teams (Ironheade, Tainted Coil).
3. Der Gastgeber drückt **Invite Friends** (Taste Y). Das ist der Einladungsknopf des Spiels; hier gibt es keine
   Freundesliste, sondern der Server lädt **alle ein, die gerade verbunden sind und in keiner Lobby sitzen**.
   Die Eingeladenen treten sofort bei, egal wo im Menü sie gerade stehen.
4. Beide sehen die Lobby mit beiden Namen. Karte und Team lassen sich wie im Spiel üblich wählen (Swap Teams,
   Change). Der Gastgeber startet mit **Start Game**.
5. „AI Practice“ ist das Spiel gegen die KI ohne Server.

Mehr als zwei Spieler: dieselben Schritte, die Lobby nimmt bis zu 8 auf.

## 4. Wenn etwas nicht klappt

- **Der Server meldet keine Verbindung:** Adresse und Port prüfen, Firewall (Port 27020, TCP), gleiches Netz.
  Im Spiel-Log (`log.txt`, auf der Switch im Spielordner) steht `steam server ...:27020 connected as ...` oder der
  Fehlergrund.
- **Einladung kommt nicht an:** der Eingeladene darf in keiner Lobby sein (im Server-Log steht `X invites Y`).
- **Mehr Information:** `STEAMLOG=1` (auf der Switch in `env.txt`) schreibt die Lobby-Aufrufe ins Log.
- **Die Spiele laufen auseinander** (Figuren an verschiedenen Stellen, Verbindungsabbruch): das Spiel rechnet die Welt auf
  jedem Gerät selbst nach und verteilt nur Eingaben. PC (x86) und Switch (ARM) rechnen bei Gleitkommazahlen nicht
  bit-genau gleich; zwei Switch untereinander oder zwei PC untereinander sind am sichersten.
  Mit `net.bEnableChecksum = true` in `Data/Config/Buddha.cfg` meldet das Spiel solche Abweichungen.

Technik: `docs/multiplayer.md`.
