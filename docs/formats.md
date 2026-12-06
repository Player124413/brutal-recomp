# dfpf v5 (`.~h` Index, `.~p` Daten)

Alle Zahlen big-endian. Ausgangspunkt war die Formatbeschreibung aus dem Quellcode von
[DoubleFine-Explorer](https://github.com/bgbennyboy/DoubleFine-Explorer) (MPL-2.0);
`tools/dfpf.py` ist eigenständig geschrieben. Geprüft: alle 94.070 Einträge der
GOG-Linux-Version 2.0.0.3 entpacken mit passender Länge.

## Header

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | char[4] | `dfpf` |
| 4 | u8 | Version (5) |
| 8 | u64 | Offset der Typtabelle |
| 16 | u64 | Offset der Namenstabelle |
| 24 | u32 | Anzahl Typen |
| 32 | u32 | Anzahl Dateien |
| 56 | u64 | Offset der Dateieinträge |

Typtabelle: je Eintrag `u32 n`, `n` Bytes Name (inkl. NUL), 12 unbekannte Bytes.

## Dateieintrag (16 Bytes)

Bitpositionen ab dem höchstwertigen Bit von Byte 0.

| Start | Länge | Inhalt |
|---|---|---|
| 0 | 24 | Größe des Rumpfs, entpackt |
| 24 | 21 | Offset in der Namenstabelle |
| 45 | 18 | Länge des Metadaten-Headers |
| 64 | 29 | Offset in `.~p` |
| 93 | 23 | Größe in `.~p` |
| 116 | 7 | Typindex |
| 124 | 4 | Kompression: 4 = keine, 8 = zlib (12 = XMem, nur Xbox) |

Die entpackten Daten sind **Metadaten-Header + Rumpf**. Das Feld bei Bit 45 haben wir
aus den Daten abgeleitet; die Vorlage wertet es nicht aus. Die übrigen Bits sind unbekannt.
