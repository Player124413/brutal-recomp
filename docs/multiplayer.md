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

## Wege zu einem eigenen Multiplayer

1. **LAN (der kleinste Schritt).** Echte Sockets in `imports_net.c` (UDP, Rundruf, `select`, nicht blockierend;
   `sockaddr_in` und `fd_set` haben auf i386 und 64-Bit-Host dieselbe Byte-Anordnung, nur `timeval` muss von 32 auf
   64 Bit umgesetzt werden). Dann läuft die vorhandene LAN-Lobby und Spiel-Sitzung zwischen zwei Rechnern/Konsolen
   im selben Netz (auch über ein VPN wie ZeroTier/Tailscale, wenn dort Rundruf geht). Offen: ob das Menü den
   LAN-Typ überhaupt anbietet (der `HostType` kommt aus dem Skript, `netHostType`).
2. **Steam nachbauen mit eigenem Server (der Wunsch).** `ISteamMatchmaking` und `ISteamNetworking` als echte
   Implementierung: Lobbys und Paketweitergabe über einen kleinen eigenen Server (Lobbyliste, Daten je Lobby,
   Weiterleitung der P2P-Pakete per UDP/TCP, Rückmeldungen als Callbacks). Etwa 20 Methoden plus 5 Rückmeldungen.
   Damit gäbe es Internetspiele ohne Steam. Der Server wäre klein (Python oder Go).
3. Sprachchat (`SteamVoice`) und Statistiken kann man auslassen.

## Was sich am PC prüfen lässt

Zwei Instanzen des Spiels gegen denselben Server, Menü bis zur Lobby per `PRESS`/`SHOT`. Ein ganzes Spiel zu zweit
lässt sich so nur schwer automatisch prüfen; das Paket-Protokoll selbst (Lobby erstellen, finden, beitreten,
Pakete hin und her) schon. Mehrspielerspiele brauchen außerdem, dass beide Rechner gleich rechnen (das Spiel
ist deterministisch auf Befehlsebene oder gleicht Zustände ab: ungeprüft, und auf ARM rechnet der Code
teils anders als auf x86, siehe NaN-Bits).

## Vorschlag

Schritt 1 (LAN) zuerst, er ist klein, braucht keinen Server und zeigt, ob die Spiel-Sitzung über unsere Rechenweise
überhaupt zusammenhält. Danach Schritt 2.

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
