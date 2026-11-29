# Spielregeln und Engine-Spezifikation

Dieses Programm ist ein inoffizielles, nicht kommerzielles Fanprojekt. Es basiert auf dem Kartenspiel Wizard von Ken Fisher. Rechteinhaber von Wizard ist die AMIGO Spiel + Freizeit GmbH, Dietzenbach. Kartenbezeichnungen und Regeln werden mit freundlicher Genehmigung von AMIGO verwendet. Alle Grafiken sind eigene Gestaltung.

Dieses Dokument ist maßgeblich für Regelkern, Simulator und Tests. Es beschreibt die 25-Jahre-Edition mit Sonderkarten und
der Hausregel zur Ansagesumme (R-11), so wie die Engine sie spielt. Jede Regel hat eine ID; Tests verweisen darauf.

ID-Präfixe: `R-` Spielregel, `N-` Kurznotation, `A-` Annahme (Schalter in `RuleConfig`, Default wie hier beschrieben),
`O-` geklärte Frage, `Q-` offene Frage. Tests mit anderen Präfixen prüfen Eigenschaften der Engine: `X-` Auslegungen des Regelkerns in Fällen,
die oben nicht eindeutig geregelt sind, `I-` Informationszustand, `B-` Bots, `S-` Such-Engine und Sampler, `F-` Merkmale der
Netze, `Z-` Netz-Bibliothek, `W-`/`M-` Wertnetz und Modelle, `P-` Browser-Schnittstelle (`wasm/PROTOKOLL.md`).

---

## 1. Material

**R-01 Kartensatz.** 67 Karten:
- 52 Zahlenkarten: 4 Farben (blau, rot, grün, gelb) × Werte 1–13,
- 4 Zauberer, 4 Narren (die Exemplare sind jeweils gleichwertig),
- 7 Sonderkarten, je einmal: Drache, Fee, Bombe, Werwolf, Jongleur, Wolke, Gestaltwandler.

**R-02 Karten-IDs.** Jede Karte hat eine eindeutige ID (`uint8_t`):

| ID | Karte |
| --- | --- |
| 0–51 | Zahlenkarte: `farbe * 13 + (wert - 1)`; Farben 0 = blau, 1 = rot, 2 = grün, 3 = gelb |
| 52–55 | Zauberer |
| 56–59 | Narren |
| 60 | Drache |
| 61 | Fee |
| 62 | Bombe |
| 63 | Werwolf |
| 64 | Jongleur |
| 65 | Wolke |
| 66 | Gestaltwandler |

Begriffe:
- **Zahlenkarte:** IDs 0–51.
- **Sonderkarte:** IDs 60–66. Zauberer und Narr sind *weder* Zahlen- noch Sonderkarte.
- **Farbkarte im Stich:** eine Zahlenkarte oder ein gespielter Jongleur/Wolke (mit angesagter Farbe), siehe R-13.

## 2. Spieler, Runden, Austeilen

**R-03 Spieler- und Rundenzahl.** 3–6 Spieler. Rundenzahl: 3 Spieler → 20, 4 → 15, 5 → 12, 6 → 10 Runden.

**R-04 Austeilen.** In Runde *r* (1-basiert) erhält jeder Spieler *r* Karten.

**R-05 Geber und Reihenfolge.** Der Geber wechselt jede Runde im Uhrzeigersinn. Ansage und erster Stich beginnen
beim Spieler links vom Geber. Alles läuft im Uhrzeigersinn.

**R-06 Reststapel.** Nach dem Austeilen bleiben immer mindestens 7 Karten im Stapel (folgt aus R-03/R-04:
höchstens 60 Karten werden ausgeteilt). Es gibt daher in jeder Runde eine aufgedeckte Trumpfkarte.

## 3. Trumpfbestimmung

**R-07 Trumpfkarte.** Die oberste Karte des Reststapels wird aufgedeckt:

| Aufgedeckt | Folge |
| --- | --- |
| Zahlenkarte | Ihre Farbe ist Trumpf |
| Zauberer, Drache, Werwolf, Jongleur, Wolke, Gestaltwandler | Der Geber wählt nach Ansicht seiner Karten eine Trumpffarbe (R-08) |
| Narr, Fee, Bombe | Kein Trumpf |

**R-08 Trumpfwahl des Gebers.** Bei den Sonderfällen aus R-07 wählt der Geber nach Ansicht seiner Karten eine
der vier Farben (siehe A-01: nicht „kein Trumpf“).

**R-09 Werwolf auf der Hand.** Hat ein Spieler den Werwolf auf der Hand, tauscht er ihn vor den Ansagen gegen die
aufgedeckte Trumpfkarte:
- Die Trumpfkarte kommt auf seine Hand und ist allen Spielern bekannt.
- Danach wählt er eine Trumpffarbe oder „kein Trumpf“. Diese Wahl ersetzt die Trumpfbestimmung aus R-07/R-08.
- Der Werwolf ist für den Rest der Runde aus dem Spiel (wird nie ausgespielt).
- Die getauschte Karte ist eine normale Handkarte, gleich welche es ist, auch die Wolke (O-08).
- Hat ein Spieler den Werwolf, **entfällt** die Trumpfwahl des Gebers nach R-08; es wählt nur der
  Werwolf-Besitzer (O-03). Das gilt auch, wenn der Geber selbst den Werwolf hat.

## 4. Ansage

**R-10 Ansage.** Im Uhrzeigersinn ab links vom Geber sagt jeder Spieler genau einmal 0 bis *r* Stiche an.
Alle Ansagen sind öffentlich.

**R-11 Hausregel Ansagesumme.** Die Summe aller Ansagen darf nicht gleich *r* sein. Der letzte Ansager darf
deshalb den Wert `r − (Summe der bisherigen Ansagen)` nicht wählen, falls dieser in 0…*r* liegt.

## 5. Ausspielen und Bedienen

**R-12 Eröffnung.** Den ersten Stich eröffnet der Spieler links vom Geber, jeden weiteren der Gewinner des
vorigen Stichs (bei Bombe siehe R-25).

**R-13 Farbe des Stichs.** Die Farbe des Stichs ist die Farbe der ersten Farbkarte im Stich. Jongleur und Wolke
zählen dabei als Zahlenkarten ihrer angesagten Farbe. Liegt noch keine Farbkarte, ist die Farbe des Stichs
(noch) nicht festgelegt.

**R-14 Bedienpflicht.** Ist die Farbe des Stichs festgelegt, der Stich nicht frei (R-17) und hat der Spieler eine
Zahlenkarte dieser Farbe auf der Hand, muss er eine Zahlenkarte dieser Farbe spielen – oder eine Karte nach R-15.
Nur Zahlenkarten lösen die Bedienpflicht aus; Jongleur und Wolke auf der Hand zählen nicht (O-04).

**R-15 Freie Karten.** Zauberer, Narr und alle Sonderkarten dürfen immer gespielt werden.

**R-16 Farbansage Jongleur/Wolke.** Wer Jongleur oder Wolke spielt, sagt dabei eine der vier Farben an
(siehe A-02: jede Farbe, auch wenn er bedienen müsste).

**R-17 Wirkung der ersten Karte auf die Bedienpflicht.**

| Erste Karte | Bedienpflicht für den Rest des Stichs |
| --- | --- |
| Zauberer, Drache, Bombe, Gestaltwandler als Zauberer | Keine, alle dürfen beliebig spielen |
| Narr, Fee, Gestaltwandler als Narr | Die nächste Farbkarte bestimmt die Farbe (R-13) – außer der Stich wird vorher frei (s. u.) |
| Jongleur, Wolke | Die angesagte Farbe muss bedient werden |
| Zahlenkarte | Ihre Farbe muss bedient werden |

**Freier Stich (O-01):** Wird nach narrenartigen Karten (Narr, Fee, Gestaltwandler als Narr) ein Zauberer, der Drache,
die Bombe oder der Gestaltwandler als Zauberer gespielt, *bevor* eine Farbkarte liegt, ist der Stich ab dann frei:
Niemand muss mehr bedienen. Für die Gewinnermittlung (R-23, R-25) bestimmt die erste Farbkarte trotzdem die Farbe
des Stichs.

**R-18 Gestaltwandler.** Wer den Gestaltwandler spielt, legt beim Ausspielen fest, ob er als Zauberer oder als
Narr gilt.

## 6. Stichgewinn

Die Regeln R-19 bis R-24 werden **in dieser Reihenfolge** geprüft; die erste zutreffende entscheidet.

**R-19 Fee schlägt Drache.** Liegen Drache und Fee im selben Stich, gewinnt die Fee.

**R-20 Drache.** Liegt der Drache im Stich (ohne Fee), gewinnt der Drache.

**R-21 Zauberer.** Sonst gewinnt der erste Zauberer im Stich. Der Gestaltwandler als Zauberer zählt als Zauberer.

**R-22 Trumpf.** Sonst gewinnt der höchste Trumpf. Jongleur hat den Wert 7½, Wolke den Wert 9¾, jeweils in ihrer
angesagten Farbe.

**R-23 Farbe des Stichs.** Sonst gewinnt die höchste Karte in der Farbe des Stichs (Jongleur 7½, Wolke 9¾ in ihrer
angesagten Farbe).

**R-24 Nur narrenartige Karten.** Liegen nur narrenartige Karten im Stich (Narr, Fee ohne Drache,
Gestaltwandler als Narr), gewinnt die erste davon.

**R-25 Bombe im Stich.**
- Der Stich wird aus dem Spiel genommen und zählt für niemanden.
- Wer ohne die Bombe gewonnen hätte (R-19 bis R-24, Bombe ignoriert), eröffnet den nächsten Stich.
- Die Bombe selbst hat keinen Rang und keine Farbe.
- Wird die Bombe eröffnet, besteht keine Bedienpflicht (R-17); für die Ermittlung „wer hätte gewonnen“ gilt
  trotzdem R-13 (erste Farbkarte bestimmt die Farbe), siehe A-05.

## 7. Effekte nach dem Stich

**R-26 Jongleur.**
- Liegt der Jongleur im Stich, gibt nach dem Stich jeder Spieler gleichzeitig eine Handkarte verdeckt an seinen
  linken Nachbarn weiter (im Uhrzeigersinn). Jeder wählt die abzugebende Karte selbst.
- Das gilt auch, wenn die Bombe im Stich liegt.
- Im letzten Stich einer Runde entfällt das Weitergeben.
- Liegt auch die Wolke im Stich, kommt erst das Weitergeben, dann die Wolke (O-05).

**R-27 Wolke.**
- Wer einen Stich gewinnt, in dem die Wolke liegt (egal wer sie gespielt hat), muss seine Ansage um +1 oder −1
  ändern (O-02).
- Liegt auch die Bombe im Stich, entfällt das.
- Die Ansage bleibt immer im Bereich 0 bis *r*: bei Ansage 0 ist nur +1 möglich, bei Ansage *r* nur −1.
- Nach einer Wolke-Änderung gilt R-11 nicht mehr (A-04).
- Eine per Jongleur weitergegebene Wolke wirkt beim Empfänger wie jede andere (Hausregel, O-07).
- Die Wolke wirkt auch im letzten Stich; die geänderte Ansage zählt für die Wertung (O-06).

## 8. Wertung

**R-28 Richtige Ansage.** Stimmt die Zahl der gewonnenen Stiche mit der (ggf. per Wolke geänderten) Ansage überein:
20 Punkte + 10 je gewonnenem Stich.

**R-29 Falsche Ansage.** Sonst −10 Punkte je Stich Abweichung.

**R-30 Spielende.** Nach der letzten Runde gewinnt, wer die meisten Punkte hat. Bei Gleichstand gibt es mehrere
Sieger.

## 9. Entscheidungen eines Spielers

**R-31 Entscheidungstypen.** Der Regelkern muss alle folgenden Entscheidungen abbilden:

| # | Entscheidung | Wer | Wann |
| --- | --- | --- | --- |
| 1 | Ansage (0…*r*, R-10/R-11) | jeder | Ansagephase |
| 2 | Karte ausspielen (R-14/R-15) | am Zug | Stichphase |
| 3 | Trumpffarbe wählen (R-08) | Geber | nach Aufdecken |
| 4 | Farbe für Jongleur oder Wolke (R-16) | Ausspieler | beim Ausspielen |
| 5 | Seite des Gestaltwandlers (R-18) | Ausspieler | beim Ausspielen |
| 6 | Werwolf-Trumpf (Farbe oder kein Trumpf, R-09) | Werwolf-Besitzer | vor den Ansagen |
| 7 | Karte weitergeben (R-26) | jeder | nach Jongleur-Stich |
| 8 | Wolke ±1 (R-27) | Wolke-Betroffener | nach Wolke-Stich |

---

## 10. Kurznotation für Karten

**N-01 Groß-/Kleinschreibung** ist egal (`Y10` = `y10`, `jo:R` = `JO:r`).

**N-02 Zahlenkarten:** `b1`…`b13`, `r1`…`r13`, `g1`…`g13`, `y1`…`y13` (blau, rot, grün, gelb). Werte ohne führende
Null; `b0`, `b14`, `b01` sind ungültig.

**N-03 Zauberer / Narr:** `W` / `N`. Die vier Exemplare sind gleichwertig; beim Parsen wird ein noch freies
Exemplar gewählt (kanonisch das mit der kleinsten ID), beim Formatieren ergibt jedes Exemplar `W` bzw. `N`.

**N-04 Sonderkarten:** `D` Drache, `F` Fee, `B` Bombe, `WW` Werwolf, `JO` Jongleur, `WO` Wolke, `GW` Gestaltwandler.

**N-05 Gespielte Sonderkarten mit Zusatz:**
- `JO:r`, `WO:g` usw.: Jongleur/Wolke, gespielt in der angegebenen Farbe (`b`, `r`, `g`, `y`).
- `GW:W` / `GW:N`: Gestaltwandler als Zauberer / als Narr.
- Ohne Zusatz bezeichnet `JO`, `WO`, `GW` die Karte auf der Hand.
- Ein Zusatz ist nur bei diesen drei Karten erlaubt.

**N-06 Fehler.** Ungültige Tokens (unbekannt, leer, falscher Zusatz, überzählige Zeichen) werden mit einem
Fehlercode abgelehnt; der Parser stürzt nie ab.

**N-07 Formatierung.** Der Formatierer erzeugt die kanonische Form: Zahlenkarten klein (`y10`), Zauberer, Narr und
Sonderkarten groß (`W`, `N`, `D`, `WW`, `JO`), Farbe im Zusatz klein (`JO:r`, `WO:g`), Seite des Gestaltwandlers
groß (`GW:W`, `GW:N`).

---

## 11. Annahmen

Die Defaults von A-01, A-02, A-04, A-05 und A-07 gelten; jede dieser Annahmen ist ein Schalter in `RuleConfig`. A-03 und A-06
sind durch die feste Regel in R-27 ersetzt und kein Schalter mehr.

| ID | Annahme | Betrifft |
| --- | --- | --- |
| A-01 | Wird Zauberer, Drache, Werwolf, Jongleur, Wolke oder Gestaltwandler aufgedeckt, darf der Geber nur eine Farbe wählen, nicht „kein Trumpf“. | R-08 |
| A-02 | Wer Jongleur oder Wolke spielt, darf jede Farbe ansagen, auch wenn er bedienen müsste. | R-16 |
| A-03 | ~~Bei Ansage 0 ist nach einer Wolke nur +1 möglich.~~ Jetzt feste Regel (R-27). | R-27 |
| A-04 | Die Hausregel zur Ansagesumme (R-11) gilt nach einer Wolke-Änderung nicht mehr. | R-27 |
| A-05 | Bei Bomben-Eröffnung: keine Bedienpflicht, aber für „wer hätte gewonnen“ bestimmt die erste Farbkarte die Farbe des Stichs. | R-25 |
| A-06 | ~~Bei Ansage *r* ist nach einer Wolke auch *r*+1 erlaubt.~~ Ersetzt durch R-27: bei Ansage *r* nur −1. | R-27 |
| A-07 | Die beim Jongleur weitergegebene Karte sehen nur Abgebender und Empfänger. (Jeder hat dabei mindestens eine Karte, weil der letzte Stich ausgenommen ist.) | R-26 |

## 12. Geklärte Fragen

| ID | Frage | Entscheidung | Umgesetzt in |
| --- | --- | --- | --- |
| O-01 | Narr/Fee/GW-als-Narr eröffnet, danach Zauberer, Drache, Bombe oder GW-als-Zauberer vor jeder Farbkarte: Bedienpflicht oder frei? | Der Stich wird frei. | R-17 |
| O-02 | Wolke: Wessen Ansage ändert sich? | Die des Gewinners des Stichs, in dem die Wolke liegt. | R-27 |
| O-03 | Aufgedeckte Sonderkarte und Werwolf auf einer Hand: Reihenfolge? | Werwolf zuerst; die Geberwahl entfällt. | R-09 |
| O-04 | Zählen Jongleur/Wolke auf der Hand für die Bedienpflicht? | Nein, nur Zahlenkarten. | R-14 |
| O-05 | Jongleur und Wolke im selben Stich: Was kommt zuerst? (vorher Q-01) | Erst die Weitergabe, dann die Wolke; wie im Ausgangsstand festgelegt (dort X-01, bestätigt am 2026-11-19), Quelle: AMIGO-Regel-FAQ vom 19.03.2026. Der Schalter `cloud_before_juggler` dreht es um. | R-26, R-27 |
| O-06 | Gilt die Wolke im letzten Stich, obwohl R-26 ihn beim Jongleur ausnimmt? (vorher Q-02) | Ja; wie im Ausgangsstand festgelegt (dort X-02, bestätigt am 2026-11-19). | R-27, R-28 |
| O-07 | Gilt eine per Jongleur weitergegebene Wolke für den Empfänger wie jede andere Handkarte? (vorher Q-03) | Ja. **Hausregel**: AMIGO regelt diesen Fall nicht. | R-26, R-27 |
| O-08 | Die Wolke ist die aufgedeckte Karte und der Werwolf-Besitzer nimmt sie: Darf er sie normal spielen? (vorher Q-04) | Ja; die aufgedeckte Karte, gleich welche, geht auf seine Hand und wird normal gespielt. Quelle: AMIGO-Blog, Sonderkarten der Jubiläumsedition (2021). | R-09, R-27 |

## 13. Offene Fragen

Derzeit keine.
