# Multiplayer: Bestandsaufnahme (2026-12-09)

Nur gelesen und gezählt, nichts davon ist gebaut oder gespielt.

## Wie das Spiel vernetzt ist

- Die Netzschicht ist `Net*` (`NetSession`, `NetSocket`, `NetPeer`, `NetLobby`, `NetRegistration`, `NetVoice` ...).
  Unter ihr gibt es zwei Verbindungsarten, gewählt in `NetLobby::CreateNetLobby(HostType, ...)` (`08ac71a0`):
  - **HostType 0 und 1 → `NetLANLobby`** (`NetLANLobby.cpp`): echte UDP-Sockets, die Lobby per Rundruf im lokalen
    Netz (`Sockaddr_in`, `HandleClientRequest`, `HandleServerReply`).
  - **alle anderen → Steam** (`SteamINetLobby`, `SteamSocket`, `SteamPeerManager`, `SteamNatDriller`,
    `SteamRegistration`, `SteamVoice` ...): Lobbys und Pakete laufen über die Steamworks-Schnittstellen.
- Importe für Sockets nutzt das Spiel selbst nur wenig (`socket bind connect listen accept send recv select
  setsockopt getsockname ioctl inet_addr inet_ntoa`); bei uns schlagen alle mit `ENETDOWN` fehl
  (`lift/run/imports_net.c`). Steam ist eine Attrappe, jede Methode liefert 0 (`imports_steam.c`).

## Welche Steam-Methoden das Spiel aufruft

Aus den Aufrufstellen (Tabellenplatz in der Schnittstelle, passt zur Steamworks-SDK-Reihenfolge von 2012):

| Schnittstelle | benutzt |
| --- | --- |
| `ISteamMatchmaking` | `RequestLobbyList`(4), `GetLobbyByIndex`(12), `CreateLobby`(13), `JoinLobby`(14), `InviteUserToLobby`(16), `GetNumLobbyMembers`(17), `GetLobbyMemberByIndex`(18), `GetLobbyData`(19), `RequestLobbyData`(28), `SetLobbyMemberLimit`(31), `SetLobbyType`(33), `SetLobbyJoinable`(34), `GetLobbyOwner`(35) |
| `ISteamNetworking` | Pakete lesen/prüfen (1, 2), Sitzung annehmen/schließen (3, 4, 6, 7), dazu `SendP2PPacket` |
| `ISteamUser` / `Friends` / `UserStats` / `Apps` / `Utils` | `GetSteamID`, Name, Statistiken/Erfolge, je 1–3 Stellen |

Dazu kommen die Rückmeldungen über `SteamAPI_RegisterCallback` / `RegisterCallResult` (bei uns leer):
`LobbyCreated_t`, `LobbyEnter_t`, `LobbyMatchList_t`, `LobbyDataUpdate_t`, `GameLobbyJoinRequested_t`.

## Stand: echte Sockets (2026-12-09)

`lift/run/imports_net.c` ist jetzt eine echte Socket-Schicht (vorher nur Fehler): `socket bind connect listen accept send
recv sendto recvfrom getsockname getpeername setsockopt ioctl select gethostname gethostbyname inet_addr inet_ntoa`.
Konstanten, `sockaddr_in`, `timeval` und `fd_set` des i386-Gastes werden auf den Host umgesetzt (auch BSD-Hosts wie
die Switch, die dafür `socketInitializeDefault()` beim ersten `socket` bekommt), Fehlernummern zurück in i386-Zahlen
(`guest_errno_of`). `gethostbyname` des eigenen Rechnernamens liefert die Adresse der Netzkarte Richtung Internet
(sonst 127.0.0.1, und die Mitspieler könnten sich nicht erreichen).

Geprüft am PC mit einem eigenen Testprogramm, das die Importe über den Gast-Stack ruft (UDP senden/empfangen mit
Absenderadresse, nicht blockierend mit `EAGAIN`, `select` mit Zeitgrenze, TCP verbinden/annehmen/senden, Namen):
alles in Ordnung. Das Spiel selbst startet damit unverändert. Noch nicht gesehen: eine echte Lobby, weil nicht
klar ist, ob das Menü den LAN-Typ anbietet (der Host-Typ kommt aus einem Skript, das im Spiel liegt).

Wichtig für Spiele zwischen verschiedenen Rechnern: das Spiel ist ein Lockstep-Spiel (Eingaben werden verteilt,
`net.SyncdInputDelay`, Prüfsummen `net.bEnableChecksum`). Alle Teilnehmer müssen also bit-genau gleich rechnen.
Zwei Switch untereinander ist das gleiche Programm und damit am ehesten sicher; PC (x86) gegen Switch (ARM)
weicht in NaN-Bits ab (siehe Differenztest) und wäre ein Risiko. Mit `net.bEnableChecksum = true` zeigt das Spiel
selbst, wenn die Zustände auseinanderlaufen.

## Stand: Steam-Ersatz mit eigenem Server (2026-12-09)

Das Menü „Multiplayer“ bietet **AI Practice, Custom Match, Matchmaking**, kein LAN: alles läuft über Steam, also
über unseren Server. Er steht und funktioniert am PC:

- `tools/steamserver.py` (Python, ohne Zusatzpakete): Lobbys und Weiterleitung der P2P-Pakete. `python3
  tools/steamserver.py --port 27020`. Nichts wird gespeichert.
- `lift/run/steamnet.c` (Client) und `lift/run/imports_steam.c` (Steamworks-Schnittstellen für das Spiel):
  `ISteamMatchmaking` (Lobby erstellen/suchen/beitreten, Daten, Mitglieder, Besitzer, Grenzen, Einladen),
  `ISteamNetworking` (Pakete senden/lesen auf 16 Kanälen), die Rückmeldungen (`LobbyCreated_t`, `LobbyEnter_t`,
  `LobbyMatchList_t`, `LobbyDataUpdate_t`, `P2PSessionRequest_t`, `P2PSessionConnectFail_t`,
  `GameLobbyJoinRequested_t`) laufen über `SteamAPI_RunCallbacks`. Einschalten mit `STEAMSERVER=host:port`
  (Umgebung, auf der Switch `env.txt`), ohne den Eintrag bleibt Steam eine Attrappe wie bisher.
- Spielername `PLAYERNAME=…`, die Kennung steht in `steamid.bin` (oder `STEAMID=…`). Achtung: das Spiel legt
  Spielstände unter der Steam-Kennung ab; eine neue Kennung ist ein neues Profil. Wer sein altes Profil behalten
  will, setzt `STEAMID=76561197960265729` (zwei Spieler dürfen aber nie dieselbe Kennung haben).
- **Einladen:** „Invite Friends“ in der Lobby (Taste Y) ruft `ActivateGameOverlay("LobbyInvite")`. Es gibt keine
  Freundesliste: der Server lädt alle ein, die gerade verbunden und in keiner Lobby sind; sie treten sofort bei.
  „Matchmaking“ und die Lobby-Suche (öffentliche Lobbys) laufen über `RequestLobbyList`.
- `STEAMLOG=1` zeigt die Lobby-Aufrufe in `log.txt`.

**Am PC gesehen (zwei Instanzen, ein Server):** Alice wählt Multiplayer → Custom Match, die Lobby entsteht auf dem
Server (Sitzungsdaten 470 Byte, Plattformparameter), Alice lädt ein, Bob tritt bei, beide sehen die Lobby mit beiden
Namen in den Team-Plätzen. Alice startet die Partie: beide Instanzen laden „Dry Ice Quarry“ und stehen
im Spiel (Alice als Ironheade, Bob als Tainted Coil). Das Paket-Protokoll (Lockstep) läuft also über den Relay.

**Noch offen / ungeprüft:**
- Bleiben die beiden Spiele über längere Zeit im Gleichschritt? (`net.bEnableChecksum = true` in `Buddha.cfg`
  meldet es). Zwei PC-Instanzen sind dasselbe Programm; Switch gegen Switch ebenso; PC gegen Switch nicht (siehe oben).
- Latenz: alle Pakete gehen über den Server (TCP). Für das Internet ist ein Server mit guter Anbindung nötig;
  für das Heimnetz reicht ein Rechner im selben Netz.
- Sprachchat, Statistiken, Bestenlisten: Attrappe.
- Matchmaking-Suche und Beitritt über „Matchmaking“ nicht ausprobiert (nur Custom Match mit Einladung).
