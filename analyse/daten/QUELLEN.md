# Quellen der Messdaten

Erzeugt von `analyse/export.mjs` aus den Protokollen des Trainings; nicht von Hand ändern.
Stand: spezialist-v1, Generationen bis gen007, letzte Messung 2026-11-27.
Die Pfade unter „Quelle“ sind relativ zum Trainings-Repo, das nicht öffentlich ist.
Verworfene Netze sind enthalten und in der Spalte `status` oder `gewaehlt` gekennzeichnet.

## policy.csv

Quelle: logs/fit-2026-11-20.csv, logs/fit-2026-11-22.csv, logs/train/fit-*.csv (je Lauf die letzte Epoche); Entscheidung aus logs/train/genNNN/bericht.md

| Spalte | Bedeutung |
| --- | --- |
| `generation` | Nummer der Generation, in der das Policy-Netz trainiert wurde. |
| `datum` | Tag des Trainingslaufs. |
| `netz` | Name des Policy-Netzes. |
| `epochen` | Zahl der Durchläufe durch die Trainingsdaten. |
| `beispiele` | Im Lauf gesehene Trainingsbeispiele, über alle Epochen gezählt. |
| `val_verlust` | Gesamtverlust auf den Validierungsdaten des Laufs nach der letzten Epoche (kleiner ist besser). |
| `val_top1_ansage` | Anteil (0 bis 1) der Validierungs-Ansagen, bei denen die erste Wahl des Netzes der ersten Wahl der Suche entspricht. |
| `val_top1_karte` | Derselbe Anteil für das Ausspielen von Karten. |
| `status` | Entscheidung des Türstehers über dieses Netz; ohne_tuersteher gilt für die Generationen vor dem Türsteher. |

## wertnetz.csv

Quelle: logs/train/verlauf.csv (RMSE), logs/train/genNNN/bericht.md (naiver Vergleichswert, Entscheidung)

| Spalte | Bedeutung |
| --- | --- |
| `generation` | Nummer der Generation, in der das Wertnetz trainiert wurde. |
| `datum` | Tag der Generation. |
| `netz` | Name des Wertnetzes. |
| `rmse_punkte` | Wurzel des mittleren quadratischen Fehlers der vorhergesagten Rundenpunkte auf den Validierungsdaten, in Punkten. |
| `rmse_naiv` | Derselbe Fehler, wenn immer der Mittelwert der Trainingsdaten vorhergesagt wird. |
| `status` | Entscheidung des Türstehers über dieses Netz. |

## tuersteher.csv

Quelle: logs/train/genNNN/bericht.md (Tabelle „Türsteher“), gegengeprüft mit logs/train/verlauf.csv

| Spalte | Bedeutung |
| --- | --- |
| `generation` | Nummer der geprüften Generation. |
| `datum` | Tag der Generation. |
| `kombination` | Geprüfte Paarung Policy-Netz/Wertnetz; „neu“ stammt aus dieser Generation, „alt“ aus der bisherigen Engine. |
| `spieler` | Zahl der Spieler am Tisch. |
| `verteilungen` | Zahl der gespielten Kartenverteilungen je Spielerzahl. |
| `differenz` | Punkte pro Runde der Plätze mit der neuen Paarung minus die der bisherigen Engine. |
| `ci95` | Halbe Breite des 95-%-Intervalls der Differenz. |
| `gewaehlt` | Ob diese Paarung übernommen wurde. |

## liga.csv

Quelle: logs/train/liga.csv (nur die Felder Heuristik und Such 400)

| Spalte | Bedeutung |
| --- | --- |
| `generation` | Generation, nach deren Entscheidung gemessen wurde. |
| `datum` | Tag der Messung. |
| `policy_netz` | Policy-Netz der gemessenen Engine. |
| `wertnetz` | Wertnetz der gemessenen Engine. |
| `feld` | Gegner auf allen übrigen Plätzen: die Heuristik oder die Suche mit 400 Welten ohne Netze. |
| `spieler` | Zahl der Spieler am Tisch. |
| `verteilungen` | Zahl der gespielten Kartenverteilungen. |
| `differenz` | Punkte pro Runde der Engine minus die des Felds. |
| `ci95` | Halbe Breite des 95-%-Intervalls der Differenz. |
| `treffer_engine` | Anteil der Runden in Prozent, in denen die Engine ihre Ansage genau getroffen hat. |
| `treffer_feld` | Derselbe Anteil für die Plätze des Felds. |
