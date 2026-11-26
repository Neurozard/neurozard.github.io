# Modelle

**Vorläufig, wird durch spezialist-v1 ersetzt.**

Beide Netze sind an das Regel-Preset `25-jahre-hausregel` gebunden (Regeln in `engine/RULES.md`: alle sieben Sonderkarten,
Hausregel R-11, Annahmen mit ihren Defaults). Mit anderen Regeln wurden sie nicht trainiert; Stufen mit Netz gibt es nur für
dieses Preset.

| Datei | Typ | Architektur | Parameter | Größe | SHA-256 |
| --- | --- | --- | ---: | ---: | --- |
| `gen004.wznn` | Policy-Netz | 1374 → 512 → 512 → 256 → Köpfe 169 / 1 / 21 | 1.147.104 | 4.588.644 Byte | `47f9f6afdd50aa24eab196f5f2c03d9f13326db6ee6b0af174111e5c25c81dba` |
| `wert006.wznn` | Wertnetz | 1090 → 128 → 64 → Köpfe 1 / 21 | 149.360 | 597.668 Byte | `1357cec76cfabbe20caa52a5b436ae6307b09ffeb45b894b82aa7af2bb4aaaa1` |

Die Prüfsummen stehen maschinenlesbar in `SHA256SUMS`; der Browser lädt nur Dateien, deren SHA-256 dort steht.

## Aus dem Dateikopf

| | `gen004.wznn` | `wert006.wznn` |
| --- | --- | --- |
| Formatversion | 1 | 1 |
| Merkmale | `FEATURE_VERSION` 1, 1374 Werte (Sicht eines Spielers, `features_encode`) | `FULL_FEATURE_VERSION` 1, 1090 Werte (alle Hände bekannt, `features_encode_full`) |
| Generation | 4 | 6 |
| Trainingsbeispiele | 36.809.118 | 75.352.064 |
| Epochen | 3 | 4 |
| Validierung | Verlust 1,367 (Policy 1,112) | RMSE 23,14 Punkte |

Köpfe des Policy-Netzes: Policy über die 169 Aktionsindizes (maskierte Softmax), Erwartungswert der Rundenpunkte
(Einheit 20 Punkte), Verteilung der eigenen Stichzahl 0–20. Das Wertnetz hat keinen Policy-Kopf.

## Einsatz

| Stufe | Bot | Modelle |
| --- | --- | --- |
| leicht | Heuristik | keine |
| mittel | `netz`: Aktion mit der höchsten Policy-Wahrscheinlichkeit | `gen004` |
| schwer | `such:zeit=500ms`: PIMC-Suche, Kandidaten aus dem Policy-Prior (k = 4, Masse 0,9); im Kartenspiel bewertet das Wertnetz die Welt einen Stich nach dem nächsten Stichbeginn, statt bis zum Rundenende zu spielen | `gen004`, `wert006` |

Format der Datei: Kopf mit Magic `WZNN`, Formatversion, Merkmalsversion und -länge, Typ (Policy oder Wertnetz), Architektur und
Metadaten, danach die Gewichte als float32 (Little Endian), am Ende eine FNV-1a-Prüfsumme über alles davor (`engine/nn/net.c`,
`net_load_mem`).
