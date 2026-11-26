/* Informationszustand: alles, was EIN Spieler über eine Runde wissen kann.
 *
 * Flaches Struct ohne Zeiger, kopierbar, ohne malloc. Bots und Such-Engine führen es aus Ereignissen der eigenen
 * Sicht (`event_view_for`).
 *
 * Aufbau:
 *   öffentlich  Regelkonfiguration, Runde, Ansagen, Stiche, laufender Stich, gespielte Karten, Phase …
 *   privat      eigene Hand, eigene Weitergabe (gegeben/erhalten), Werwolf-Trumpfkarte
 *   abgeleitet  Fehlfarben je Gegner, sicher bekannte Karten je Gegner, Menge der unbekannten Karten
 *
 * Die abgeleiteten Angaben sind immer *korrekt* (nie falsch positiv); sie dürfen unvollständig sein.
 * `infostate_consistent_with` prüft genau das gegen die Wahrheit. */
#ifndef WIZARD_CORE_INFOSTATE_H
#define WIZARD_CORE_INFOSTATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "core/round.h"

/* Ein abgeschlossener Stich (öffentlich). */
typedef struct {
    Card cards[MAX_PLAYERS];      /* in Spielreihenfolge ab leader */
    uint8_t vars[MAX_PLAYERS];
    uint8_t leader;
    uint8_t winner;               /* bei Bombe: wer ohne Bombe gewonnen hätte */
    bool bombed;
} TrickRecord;

typedef struct {
    /* --- öffentlich --- */
    RuleConfig cfg;
    uint8_t me;                 /* Sitz des Betrachters */
    uint8_t round, dealer, phase, current, leader;
    uint8_t trick_len, tricks_played, bomb_tricks, bids_made, pass_count;
    uint8_t werewolf_player;    /* Besitzer des Werwolfs nach dem Tausch oder NO_PLAYER */
    uint8_t trump_card;         /* ursprünglich aufgedeckte Karte oder CARD_NONE */
    uint8_t stack_size;         /* Karten im verdeckten Reststapel (ohne aufgedeckte Karte); ändert sich nie */
    int8_t trump;               /* Trumpffarbe 0–3, SUIT_NONE = keiner (oder noch nicht gewählt) */
    int8_t trick_suit;          /* Farbe des laufenden Stichs, SUIT_NONE = noch keine */
    bool trick_free;
    bool juggler_pending, cloud_pending;
    int8_t bids[MAX_PLAYERS];
    uint8_t tricks_won[MAX_PLAYERS];
    Card trick_card[MAX_PLAYERS];
    uint8_t trick_var[MAX_PLAYERS];
    CardSet played;             /* Karten aus abgeschlossenen Stichen */
    CardSet out;                /* aus dem Spiel: inaktive Sonderkarten, Werwolf nach dem Tausch */
    TrickRecord tricks[MAX_ROUND_CARDS];  /* abgeschlossene Stiche, Index 0 … tricks_played-1 */

    /* --- privat --- */
    CardSet hand;               /* eigene Hand (inkl. Werwolf-Trumpfkarte nach dem Tausch) */
    Card pass_pick;             /* meine gewählte Weitergabe, solange der Tausch aussteht (sonst CARD_NONE) */
    Card given;                 /* Karte, die ich weitergegeben habe (an den linken Nachbarn), sonst CARD_NONE */
    Card received;              /* Karte, die ich erhalten habe (vom rechten Nachbarn), sonst CARD_NONE */

    /* --- abgeleitet --- */
    uint8_t void_suits[MAX_PLAYERS];  /* Bit s: Spieler hat sicher keine Zahlenkarte der Farbe s (nur Gegner) */
    CardSet known[MAX_PLAYERS];       /* Karten, die sicher auf der Hand von Spieler p liegen (nur Gegner) */
    CardSet unknown;                  /* Karten, die weder meine Hand noch gespielt noch ausgeschieden noch im Stich
                                         noch die offene Trumpfkarte noch sicher bekannt sind (Gegnerhände + Stapel) */
} InfoState;

_Static_assert(sizeof(InfoState) < 1024, "InfoState muss unter 1 KB bleiben");

/* --- Aufbau ------------------------------------------------------------------ */

/* Startzustand nach dem Austeilen aus Sicht von `me`: eigene Hand wie ausgeteilt (vor einem Werwolf-Tausch) und
 * aufgedeckte Karte (CARD_NONE, wenn kein Stapel übrig bleibt). Hält `me` den Werwolf, wird er hier getauscht
 * (R-09). Gleiche Prüfungen und Phasen wie round_setup. */
SetupStatus infostate_init(InfoState *is, const RuleConfig *cfg, int round, int dealer, int me, CardSet hand,
                           Card trump_card);

/* Startzustand aus einem frisch aufgesetzten RoundState (nach round_setup/round_init). false, wenn die Runde
 * schon begonnen hat (Stiche oder Ansagen) – der Startzustand ist nur dort aus der Wahrheit ableitbar. */
bool infostate_from_round(InfoState *is, const RoundState *s, int me);

/* Ein anderer Spieler `who` tauscht den Werwolf gegen die aufgedeckte Karte (R-09, bekannt gegeben bevor die erste
 * Ansage fällt). Die Trumpfkarte liegt danach sicher auf seiner Hand; er wählt den Trumpf. false (Zustand
 * unverändert), wenn das nicht möglich ist (schon Ansagen, Werwolf auf meiner Hand oder offene Karte, …). */
bool infostate_announce_werewolf(InfoState *is, int who);

/* --- Ereignisse -------------------------------------------------------------- */

/* Ereignis in der Sicht von Spieler `me`: fremde Weitergaben werden zu CARD_UNKNOWN; von der abschließenden
 * Weitergabe bleiben nur die eigene abgegebene und die erhaltene Karte sichtbar (A-07). Die Spieleranzahl
 * ergibt sich aus den belegten Einträgen von `passed`. */
void event_view_for(const RoundEvent *ev, int me, RoundEvent *out);

/* Ist das Ereignis (in der Sicht dieses Spielers) möglich? Prüft nur, was sicher unmöglich ist (Regeln für
 * eigene Züge, Widerspruch zu sicherem Wissen bei fremden). Bei Ablehnung steht eine Begründung in `why`. */
bool infostate_check_event(const InfoState *is, const RoundEvent *ev, char *why, size_t why_cap);

/* Nimmt ein Ereignis in der Sicht des Spielers auf (inkrementell). false, wenn es nicht möglich ist
 * (dann bleibt der Zustand unverändert). */
bool infostate_observe(InfoState *is, const RoundEvent *ev);

/* --- Abfragen ---------------------------------------------------------------- */

/* Legale Aktionen des Betrachters, nach Index sortiert; 0, wenn er nicht am Zug ist. */
int infostate_legal_own_actions(const InfoState *is, Action *out);
/* Handgröße von Spieler p (auch bei Gegnern genau bekannt). */
int infostate_hand_size(const InfoState *is, int p);
/* Anzahl Karten auf der Hand von p, die nicht sicher bekannt sind. */
int infostate_unknown_count(const InfoState *is, int p);
/* Kann Spieler p die Karte jetzt auf der Hand halten (nach allem, was bekannt ist)? */
bool infostate_possible(const InfoState *is, int p, Card c);
/* Punkte der Runde, wenn jetzt Schluss wäre (wie round_scores). */
void infostate_scores(const InfoState *is, int *out);
/* Ein RoundState-Schatten mit allem Öffentlichen und der eigenen Hand (andere Hände leer). Für Legalitätsprüfung
 * und Wertung; nicht zum Weiterspielen geeignet. `as_player` ist der Spieler, der am Zug sein soll. */
void infostate_shadow(const InfoState *is, RoundState *out, int as_player);

/* Verträgt sich alles Öffentliche, Private und Abgeleitete mit der Wahrheit? (Fuzzing; genau die Invarianten:
 * öffentliche Felder gleich, eigene Hand gleich, Handgrößen, bekannte Karten und Fehlfarben stimmen,
 * `unknown` = Stapel + Gegnerhände ohne bekannte Karten.) */
bool infostate_consistent_with(const InfoState *is, const RoundState *truth);

/* Lesbare Ausgabe (Kurznotation). */
size_t infostate_format(const InfoState *is, char *buf, size_t cap);
void infostate_print(const InfoState *is, FILE *f);

#endif
