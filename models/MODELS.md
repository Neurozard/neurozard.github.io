# Modelle

`spezialist-v1`: Spezialist für 25 Jahre + Hausregel, eingefroren am 2026-11-27. Er besteht aus einem Policy-Netz und einem
Wertnetz.

Beide Netze sind an das Regel-Preset `25-jahre-hausregel` gebunden (Regeln in `engine/RULES.md`: alle sieben Sonderkarten,
Hausregel R-11, Annahmen mit ihren Defaults), gelernt für 3 bis 6 Spieler. Mit anderen Regeln wurden sie nicht trainiert;
Stufen mit Netz gibt es nur für dieses Preset.

| Datei | Typ | Architektur | Parameter | Größe | SHA-256 |
| --- | --- | --- | ---: | ---: | --- |
| `gen007.wznn` | Policy-Netz | 1374 → 512 → 512 → 256 → Köpfe 169 / 1 / 21 | 1.147.104 | 4.588.644 Byte | `443ec67668597c1afec543181bb4564ebd09807a568831a686b9779c180202f2` |
| `wert006.wznn` | Wertnetz | 1090 → 128 → 64 → Köpfe 1 / 21 | 149.360 | 597.668 Byte | `1357cec76cfabbe20caa52a5b436ae6307b09ffeb45b894b82aa7af2bb4aaaa1` |

Die Prüfsummen stehen maschinenlesbar in `SHA256SUMS`; der Browser nimmt nur Modelle an, deren SHA-256 dazu passt.

Eingabe des Policy-Netzes sind 1374 Merkmale aus der Sicht eines Spielers (`FEATURE_VERSION` 1, `features_encode`), Eingabe
des Wertnetzes 1090 Merkmale mit allen Händen (`FULL_FEATURE_VERSION` 1, `features_encode_full`). Köpfe des Policy-Netzes:
Policy über die 169 Aktionsindizes (maskierte Softmax), Erwartungswert der Rundenpunkte (Einheit 20 Punkte), Verteilung
der eigenen Stichzahl 0–20. Das Wertnetz hat keinen Policy-Kopf.

## Einsatz

| Stufe | Bot | Modelle |
| --- | --- | --- |
| leicht | Heuristik | keine |
| mittel | `netz`: Aktion mit der höchsten Policy-Wahrscheinlichkeit | `gen007` |
| schwer | `such`: PIMC-Suche mit 500 bis 1500 ms je Zug, Kandidaten aus dem Policy-Prior (k = 4, Masse 0,9); im Kartenspiel bewertet das Wertnetz die Welt einen Stich nach dem nächsten Stichbeginn, statt bis zum Rundenende zu spielen | `gen007`, `wert006` |

Format der Datei: Kopf mit Magic `WZNN`, Formatversion, Merkmalsversion und -länge, Typ (Policy oder Wertnetz), Architektur und
Metadaten, danach die Gewichte als float32 (Little Endian), am Ende eine FNV-1a-Prüfsumme über alles davor (`engine/nn/net.c`,
`net_load_mem`).
