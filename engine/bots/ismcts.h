/* Single-Observer-ISMCTS: Baumsuche über die eigene Informationsmenge.
 *
 * Jede Iteration zieht eine Welt (sampler) und steigt im Baum ab; ausgewählt wird per UCB (mit Verfügbarkeitszählung der
 * Aktionen, wie in ISMCTS üblich) unter den Aktionen, die in *dieser* Welt legal sind; neue Aktionen werden einzeln
 * hinzugefügt. Danach spielt dieselbe Rollout-Politik wie bei PIMC (Heuristik mit perfekter Information in der Welt) die Runde
 * zu Ende. Auch die Züge der Gegner stehen als Kanten im Baum (jeder Spieler maximiert seine eigenen Rundenpunkte). Gewählt
 * wird die am häufigsten besuchte Aktion der Wurzel.
 *
 * Budget wie bei PIMC: `samples` Welten je Wurzelaktion (damit sind PIMC und ISMCTS bei gleicher Zahl von Rollouts vergleichbar:
 * Iterationen = samples × Zahl der legalen Aktionen) oder Zeitbudget. Parallelisierung: feste Zahl unabhängiger Bäume
 * (Wurzelparallelisierung), deren Wurzelstatistik addiert wird – das Ergebnis hängt nicht von der Threadzahl ab.
 * Die Jongleur-Weitergabe entscheidet PIMC (die Wahl der Gegner ist verdeckt). */
#ifndef WIZARD_BOTS_ISMCTS_H
#define WIZARD_BOTS_ISMCTS_H

#include "bots/search.h"

/* Wie search_decide, aber mit ISMCTS. `res->act[i].mean/se` sind Punkte der Runde aus den Besuchen der Wurzelkante,
 * `res->best` die am häufigsten besuchte Aktion. */
bool ismcts_decide(const SearchParams *p, const InfoState *is, SearchResult *res);

#endif
